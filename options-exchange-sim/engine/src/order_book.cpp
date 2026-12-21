#include "engine/order_book.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace engine {

OrderBook::OrderBook(std::string symbol, std::pmr::memory_resource* memory)
    : symbol_(std::move(symbol)), bids_(memory), asks_(memory), index_(memory) {}

void OrderBook::set_trade_callback(TradeCallback callback) {
    trade_callback_ = std::move(callback);
}

void OrderBook::validate_quantity(Quantity quantity) {
    if (quantity <= 0) {
        throw std::invalid_argument("quantity must be positive");
    }
}

void OrderBook::validate_price(Price price) {
    if (price <= 0) {
        throw std::invalid_argument("price must be positive");
    }
}

ExecutionResult OrderBook::add_limit_order(Side side, Price price, Quantity quantity) {
    validate_price(price);
    validate_quantity(quantity);
    const OrderId id = next_order_id_++;
    return submit_limit_order(id, side, price, quantity);
}

ExecutionResult OrderBook::add_market_order(Side side, Quantity quantity) {
    validate_quantity(quantity);
    const OrderId id = next_order_id_++;

    Quantity remaining = quantity;
    Quantity filled = 0;
    match(side, std::nullopt, remaining, id, filled);

    // Market orders never rest: any unfilled remainder is dropped. See the
    // class-level docs in order_book.hpp for why this policy was chosen.
    return ExecutionResult{id, filled, remaining, /*resting=*/false};
}

ExecutionResult OrderBook::submit_limit_order(OrderId id, Side side, Price price,
                                               Quantity quantity) {
    Quantity remaining = quantity;
    Quantity filled = 0;
    match(side, price, remaining, id, filled);

    bool resting = false;
    if (remaining > 0) {
        auto* memory = index_.get_allocator().resource();
        PriceLevel& level = (side == Side::Buy)
            ? bids_.try_emplace(price, memory).first->second
            : asks_.try_emplace(price, memory).first->second;
        level.orders.push_back(Order{id, side, price, remaining, next_sequence_++});
        level.total_quantity += remaining;
        index_[id] = OrderLocation{side, price, std::prev(level.orders.end())};
        resting = true;
    }

    return ExecutionResult{id, filled, remaining, resting};
}

void OrderBook::match(Side side, std::optional<Price> limit_price, Quantity& remaining,
                       OrderId incoming_id, Quantity& filled) {
    if (side == Side::Buy) {
        while (remaining > 0 && !asks_.empty()) {
            auto level_it = asks_.begin();
            const Price level_price = level_it->first;
            if (limit_price.has_value() && level_price > *limit_price) {
                break;  // best ask no longer crosses the buy limit
            }
            PriceLevel& level = level_it->second;

            while (remaining > 0 && !level.orders.empty()) {
                Order& resting = level.orders.front();
                const Quantity traded = std::min(remaining, resting.quantity);

                if (trade_callback_) {
                    trade_callback_(Fill{resting.id, incoming_id, level_price, traded,
                                          side, next_sequence_++});
                }

                remaining -= traded;
                resting.quantity -= traded;
                level.total_quantity -= traded;
                filled += traded;

                if (resting.quantity == 0) {
                    index_.erase(resting.id);
                    level.orders.pop_front();
                }
            }

            if (level.orders.empty()) {
                asks_.erase(level_it);
            }
        }
    } else {
        while (remaining > 0 && !bids_.empty()) {
            auto level_it = bids_.begin();
            const Price level_price = level_it->first;
            if (limit_price.has_value() && level_price < *limit_price) {
                break;  // best bid no longer crosses the sell limit
            }
            PriceLevel& level = level_it->second;

            while (remaining > 0 && !level.orders.empty()) {
                Order& resting = level.orders.front();
                const Quantity traded = std::min(remaining, resting.quantity);

                if (trade_callback_) {
                    trade_callback_(Fill{resting.id, incoming_id, level_price, traded,
                                          side, next_sequence_++});
                }

                remaining -= traded;
                resting.quantity -= traded;
                level.total_quantity -= traded;
                filled += traded;

                if (resting.quantity == 0) {
                    index_.erase(resting.id);
                    level.orders.pop_front();
                }
            }

            if (level.orders.empty()) {
                bids_.erase(level_it);
            }
        }
    }
}

void OrderBook::erase_resting_order(const OrderLocation& location) {
    if (location.side == Side::Buy) {
        auto level_it = bids_.find(location.price);
        PriceLevel& level = level_it->second;
        level.total_quantity -= location.iterator->quantity;
        level.orders.erase(location.iterator);
        if (level.orders.empty()) {
            bids_.erase(level_it);
        }
    } else {
        auto level_it = asks_.find(location.price);
        PriceLevel& level = level_it->second;
        level.total_quantity -= location.iterator->quantity;
        level.orders.erase(location.iterator);
        if (level.orders.empty()) {
            asks_.erase(level_it);
        }
    }
}

bool OrderBook::cancel_order(OrderId id) {
    auto found = index_.find(id);
    if (found == index_.end()) {
        return false;
    }
    erase_resting_order(found->second);
    index_.erase(found);
    return true;
}

std::optional<ExecutionResult> OrderBook::modify_order(OrderId id, Price new_price,
                                                         Quantity new_quantity) {
    validate_price(new_price);
    validate_quantity(new_quantity);

    auto found = index_.find(id);
    if (found == index_.end()) {
        return std::nullopt;
    }

    const OrderLocation location = found->second;
    const bool same_price = (new_price == location.price);
    const bool quantity_decreased_or_equal = (new_quantity <= location.iterator->quantity);

    if (same_price && quantity_decreased_or_equal) {
        // In-place update: time priority (FIFO position) is preserved.
        const Quantity delta = location.iterator->quantity - new_quantity;
        location.iterator->quantity = new_quantity;

        PriceLevel& level = (location.side == Side::Buy) ? bids_.at(location.price)
                                                           : asks_.at(location.price);
        level.total_quantity -= delta;

        return ExecutionResult{id, 0, new_quantity, /*resting=*/true};
    }

    // Price change, or quantity increase: loses time priority. Remove the
    // old resting order and re-submit under the same id, which naturally
    // sends it to the back of the (possibly new) price level's queue and
    // allows immediate matching if the new terms are marketable.
    erase_resting_order(location);
    index_.erase(found);
    return submit_limit_order(id, location.side, new_price, new_quantity);
}

std::optional<Price> OrderBook::best_bid() const {
    if (bids_.empty()) return std::nullopt;
    return bids_.begin()->first;
}

std::optional<Price> OrderBook::best_ask() const {
    if (asks_.empty()) return std::nullopt;
    return asks_.begin()->first;
}

Quantity OrderBook::quantity_at(Side side, Price price) const {
    if (side == Side::Buy) {
        auto it = bids_.find(price);
        return it == bids_.end() ? 0 : it->second.total_quantity;
    }
    auto it = asks_.find(price);
    return it == asks_.end() ? 0 : it->second.total_quantity;
}

std::optional<Quantity> OrderBook::order_quantity(OrderId id) const {
    auto it = index_.find(id);
    if (it == index_.end()) return std::nullopt;
    return it->second.iterator->quantity;
}

}  // namespace engine
