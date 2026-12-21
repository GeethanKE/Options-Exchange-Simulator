#pragma once

#include <cstdint>
#include <functional>
#include <list>
#include <map>
#include <memory_resource>
#include <optional>
#include <string>
#include <unordered_map>

namespace engine {

// ---------------------------------------------------------------------------
// Core types
// ---------------------------------------------------------------------------

using OrderId = std::uint64_t;

// Price and Quantity are integers rather than floating point. This makes
// std::map ordering and equality exact (no epsilon comparisons) and avoids
// floating-point rounding bugs in a matching engine. Callers working with
// decimal prices should scale them to an integer tick size before calling
// into the book (e.g. $101.25 -> 10125 with a tick size of $0.01) and scale
// back out when displaying results.
using Price = std::int64_t;
using Quantity = std::int64_t;

enum class Side { Buy, Sell };

// A single resting order in the book. `quantity` is the order's *current
// open* (unfilled) size -- it is decremented in place as the order is
// matched, and updated in place by modify_order() when priority is
// preserved.
struct Order {
    OrderId id;
    Side side;
    Price price;
    Quantity quantity;
    std::uint64_t sequence;  // monotonically increasing submission order,
                              // useful for diagnostics/tests; the FIFO list
                              // position is what actually drives matching.
};

// One price level: a time-ordered (FIFO) queue of resting orders sharing a
// price, plus the aggregate open quantity at that price for O(1) depth
// queries. std::pmr::list is used (rather than std::deque/vector) so that
// cancelling or matching an order anywhere in the queue does not invalidate
// iterators/references to any *other* order at the same level -- this is
// what makes O(1) cancel/modify via a stored iterator safe.
struct PriceLevel {
    explicit PriceLevel(std::pmr::memory_resource* memory = std::pmr::get_default_resource())
        : orders(memory) {}
    std::pmr::list<Order> orders;
    Quantity total_quantity = 0;
};

// Emitted once per matched (maker, taker) pair. `maker_order_id` is the
// resting order that was hit; `taker_order_id` is the incoming order that
// crossed the book. Trade price is always the resting (maker) order's
// price, per standard price-time-priority matching convention.
struct Fill {
    OrderId maker_order_id;
    OrderId taker_order_id;
    Price price;
    Quantity quantity;
    Side taker_side;
    std::uint64_t sequence;
};

using TradeCallback = std::function<void(const Fill&)>;

// Result of submitting or modifying an order.
struct ExecutionResult {
    OrderId order_id = 0;
    Quantity filled_quantity = 0;
    // For a limit order that ends up resting, this is the open quantity
    // left in the book. For a market order (which never rests), this is
    // the unfilled remainder that was *dropped* due to insufficient
    // liquidity (see add_market_order() docs below).
    Quantity remaining_quantity = 0;
    // True if `remaining_quantity` is actually sitting in the book waiting
    // to be matched; false if there is nothing left, or (for market
    // orders) the remainder was dropped rather than queued.
    bool resting = false;
};

// ---------------------------------------------------------------------------
// OrderBook
// ---------------------------------------------------------------------------
//
// Single-instrument limit order book with strict price-time priority.
//
// Internals (as specified):
//   - std::map<Price, PriceLevel> per side, ordered so that begin() is
//     always the best price (bids: highest price first, via
//     std::greater<Price>; asks: lowest price first, via the default
//     std::less<Price>).
//   - std::unordered_map<OrderId, OrderLocation> for O(1) cancel/modify
//     lookup. OrderLocation stores the side, price, and a std::pmr::list
//     iterator, which is the stable, O(1)-erase equivalent of a raw
//     Order* into the owning PriceLevel's FIFO queue.
//
// Modify semantics (documented, single chosen behavior):
//   - Decreasing (or keeping) quantity at the *same* price updates the
//     resting order in place and preserves its time priority (its
//     position in the FIFO queue does not change). This matches standard
//     exchange behavior (e.g. reducing size does not forfeit queue
//     position).
//   - Increasing quantity, or changing price at all, is treated as a
//     cancel + re-submit: the order loses its time priority and is placed
//     at the back of the (possibly new) price level's queue. Because this
//     re-submits via the normal add path, a modify that makes the order
//     marketable will execute immediately against the book, exactly like
//     submitting a fresh limit order.
//
// Market order semantics (documented, single chosen behavior):
//   - Market orders never rest in the book. They sweep price levels on the
//     opposite side, best price first, until either fully filled or the
//     book is exhausted. Any unfilled remainder when liquidity runs out is
//     dropped (i.e. a partial fill occurs and the remainder is implicitly
//     cancelled/rejected) rather than being queued -- consistent with
//     typical IOC ("immediate-or-cancel") market order behavior on real
//     exchanges. Callers can detect this via
//     ExecutionResult::remaining_quantity (> 0) together with
//     ExecutionResult::resting (== false).
class OrderBook {
public:
    // The resource must outlive the book. A book owns iterators into its own
    // queues, so copying or assigning across allocators would invalidate IDs.
    explicit OrderBook(std::string symbol,
                       std::pmr::memory_resource* memory = std::pmr::get_default_resource());
    OrderBook(OrderBook&&) = default;
    OrderBook(const OrderBook&) = delete;
    OrderBook& operator=(const OrderBook&) = delete;
    OrderBook& operator=(OrderBook&&) = delete;

    const std::string& symbol() const noexcept { return symbol_; }

    // Registers a callback invoked once per matched (maker, taker) pair.
    // Replaces any previously set callback.
    void set_trade_callback(TradeCallback callback);

    // Submits a limit order. Matches immediately against any crossing
    // liquidity on the opposite side (price-time priority); any unfilled
    // remainder rests in the book at `price`.
    // Throws std::invalid_argument if price <= 0 or quantity <= 0.
    ExecutionResult add_limit_order(Side side, Price price, Quantity quantity);

    // Submits a market order. Sweeps the opposite side of the book at
    // whatever prices are available; never rests (see class-level docs for
    // the insufficient-liquidity policy).
    // Throws std::invalid_argument if quantity <= 0.
    ExecutionResult add_market_order(Side side, Quantity quantity);

    // Cancels a resting order. Returns false if no resting order with that
    // id exists (already filled, already cancelled, or never existed).
    bool cancel_order(OrderId id);

    // Modifies a resting order's price and/or quantity (see class-level
    // docs for the exact priority-preservation rules). Returns
    // std::nullopt if no resting order with that id exists.
    // Throws std::invalid_argument if new_quantity <= 0 or new_price <= 0.
    std::optional<ExecutionResult> modify_order(OrderId id, Price new_price,
                                                 Quantity new_quantity);

    // --- Read-only accessors (mainly useful for tests/diagnostics) ---

    std::optional<Price> best_bid() const;
    std::optional<Price> best_ask() const;

    // Aggregate open quantity resting at `price` on `side`; 0 if nothing
    // rests there.
    Quantity quantity_at(Side side, Price price) const;

    // Open quantity remaining for a specific resting order id, or
    // std::nullopt if it is not currently resting in the book.
    std::optional<Quantity> order_quantity(OrderId id) const;

    // Total number of orders currently resting in the book.
    std::size_t order_count() const noexcept { return index_.size(); }

private:
    struct OrderLocation {
        Side side;
        Price price;
        std::pmr::list<Order>::iterator iterator;
    };

    // Bids: best (highest) price first. Asks: best (lowest) price first.
    using BidLevels = std::pmr::map<Price, PriceLevel, std::greater<Price>>;
    using AskLevels = std::pmr::map<Price, PriceLevel, std::less<Price>>;

    ExecutionResult submit_limit_order(OrderId id, Side side, Price price,
                                        Quantity quantity);

    // Matches `remaining` units of an incoming order of `side` against the
    // opposite book. If `limit_price` has a value, matching stops once the
    // opposite side's best price no longer crosses it (limit order
    // behavior); if empty, matching sweeps at any available price (market
    // order behavior). Decrements `remaining`, increments `filled`, and
    // invokes the trade callback for each matched pair.
    void match(Side side, std::optional<Price> limit_price, Quantity& remaining,
               OrderId incoming_id, Quantity& filled);

    void erase_resting_order(const OrderLocation& location);

    static void validate_quantity(Quantity quantity);
    static void validate_price(Price price);

    std::string symbol_;
    BidLevels bids_;
    AskLevels asks_;
    std::pmr::unordered_map<OrderId, OrderLocation> index_;
    TradeCallback trade_callback_;
    OrderId next_order_id_ = 1;
    std::uint64_t next_sequence_ = 1;
};

}  // namespace engine
