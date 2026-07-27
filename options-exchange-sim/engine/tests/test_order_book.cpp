#include <catch2/catch_test_macros.hpp>

#include <vector>

#include "engine/order_book.hpp"

using engine::ExecutionResult;
using engine::Fill;
using engine::OrderBook;
using engine::OrderId;
using engine::Price;
using engine::Quantity;
using engine::Side;

namespace {

// Wires an OrderBook's trade callback to append every Fill into `fills`,
// so tests can assert on exact match order (price-time priority) as well
// as quantities.
OrderBook make_recording_book(std::vector<Fill>& fills) {
    OrderBook book("TEST");
    book.set_trade_callback([&fills](const Fill& fill) { fills.push_back(fill); });
    return book;
}

}  // namespace

TEST_CASE("full fill: matching-size orders fully execute both sides", "[engine][fill]") {
    std::vector<Fill> fills;
    OrderBook book = make_recording_book(fills);

    const ExecutionResult sell = book.add_limit_order(Side::Sell, 100, 50);
    REQUIRE(sell.remaining_quantity == 50);
    REQUIRE(sell.resting);

    const ExecutionResult buy = book.add_limit_order(Side::Buy, 100, 50);

    REQUIRE(buy.filled_quantity == 50);
    REQUIRE(buy.remaining_quantity == 0);
    REQUIRE_FALSE(buy.resting);

    REQUIRE(fills.size() == 1);
    CHECK(fills[0].maker_order_id == sell.order_id);
    CHECK(fills[0].taker_order_id == buy.order_id);
    CHECK(fills[0].price == 100);
    CHECK(fills[0].quantity == 50);
    CHECK(fills[0].taker_side == Side::Buy);

    // Both orders are fully consumed: nothing left resting anywhere.
    CHECK(book.order_count() == 0);
    CHECK_FALSE(book.best_bid().has_value());
    CHECK_FALSE(book.best_ask().has_value());
}

TEST_CASE("partial fill", "[engine][fill]") {
    std::vector<Fill> fills;
    OrderBook book = make_recording_book(fills);

    SECTION("incoming order smaller than resting order") {
        const ExecutionResult sell = book.add_limit_order(Side::Sell, 100, 100);
        const ExecutionResult buy = book.add_limit_order(Side::Buy, 100, 40);

        REQUIRE(buy.filled_quantity == 40);
        REQUIRE(buy.remaining_quantity == 0);
        REQUIRE_FALSE(buy.resting);

        REQUIRE(fills.size() == 1);
        CHECK(fills[0].quantity == 40);

        // The resting sell order is partially filled and still in the book.
        const auto remaining = book.order_quantity(sell.order_id);
        REQUIRE(remaining.has_value());
        CHECK(*remaining == 60);
        CHECK(book.quantity_at(Side::Sell, 100) == 60);
    }

    SECTION("incoming order larger than resting order") {
        const ExecutionResult sell = book.add_limit_order(Side::Sell, 100, 50);
        const ExecutionResult buy = book.add_limit_order(Side::Buy, 100, 120);

        REQUIRE(buy.filled_quantity == 50);
        REQUIRE(buy.remaining_quantity == 70);
        REQUIRE(buy.resting);

        // The sell order is fully consumed and removed from the book...
        CHECK_FALSE(book.order_quantity(sell.order_id).has_value());
        // ...and the unfilled remainder of the buy order now rests.
        CHECK(book.best_bid() == Price{100});
        CHECK(book.quantity_at(Side::Buy, 100) == 70);
    }
}

TEST_CASE("price-time priority: earlier order at the same price fills first",
          "[engine][priority]") {
    std::vector<Fill> fills;
    OrderBook book = make_recording_book(fills);

    const ExecutionResult first = book.add_limit_order(Side::Sell, 100, 50);
    const ExecutionResult second = book.add_limit_order(Side::Sell, 100, 50);

    const ExecutionResult buy = book.add_limit_order(Side::Buy, 100, 70);

    REQUIRE(buy.filled_quantity == 70);
    REQUIRE(fills.size() == 2);

    // The order submitted first must be matched first, even though both
    // sit at the same price.
    CHECK(fills[0].maker_order_id == first.order_id);
    CHECK(fills[0].quantity == 50);
    CHECK(fills[1].maker_order_id == second.order_id);
    CHECK(fills[1].quantity == 20);

    CHECK_FALSE(book.order_quantity(first.order_id).has_value());
    const auto second_remaining = book.order_quantity(second.order_id);
    REQUIRE(second_remaining.has_value());
    CHECK(*second_remaining == 30);
}

TEST_CASE("cancel removes a resting order", "[engine][cancel]") {
    std::vector<Fill> fills;
    OrderBook book = make_recording_book(fills);

    const ExecutionResult order = book.add_limit_order(Side::Buy, 100, 50);
    REQUIRE(book.order_count() == 1);

    CHECK(book.cancel_order(order.order_id));
    CHECK(book.order_count() == 0);
    CHECK_FALSE(book.best_bid().has_value());
    CHECK_FALSE(book.order_quantity(order.order_id).has_value());

    // Cancelling an already-cancelled (or unknown) id fails cleanly.
    CHECK_FALSE(book.cancel_order(order.order_id));
    CHECK_FALSE(book.cancel_order(999999));

    // A crossing sell order now finds nothing to match against.
    const ExecutionResult sell = book.add_limit_order(Side::Sell, 100, 10);
    CHECK(fills.empty());
    CHECK(sell.resting);
}

TEST_CASE("modify decreasing quantity preserves time priority", "[engine][modify]") {
    std::vector<Fill> fills;
    OrderBook book = make_recording_book(fills);

    const ExecutionResult a = book.add_limit_order(Side::Sell, 100, 50);
    const ExecutionResult b = book.add_limit_order(Side::Sell, 100, 50);

    const auto modify_result = book.modify_order(a.order_id, 100, 30);
    REQUIRE(modify_result.has_value());
    CHECK(modify_result->remaining_quantity == 30);
    CHECK(modify_result->resting);
    CHECK(modify_result->filled_quantity == 0);

    const ExecutionResult buy = book.add_limit_order(Side::Buy, 100, 40);
    REQUIRE(buy.filled_quantity == 40);
    REQUIRE(fills.size() == 2);

    // `a` kept its place at the front of the queue despite the modify.
    CHECK(fills[0].maker_order_id == a.order_id);
    CHECK(fills[0].quantity == 30);
    CHECK(fills[1].maker_order_id == b.order_id);
    CHECK(fills[1].quantity == 10);
}

TEST_CASE("modify increasing quantity loses time priority", "[engine][modify]") {
    std::vector<Fill> fills;
    OrderBook book = make_recording_book(fills);

    const ExecutionResult a = book.add_limit_order(Side::Sell, 100, 50);
    const ExecutionResult b = book.add_limit_order(Side::Sell, 100, 50);

    const auto modify_result = book.modify_order(a.order_id, 100, 80);
    REQUIRE(modify_result.has_value());
    CHECK(modify_result->remaining_quantity == 80);
    CHECK(modify_result->resting);

    const ExecutionResult buy = book.add_limit_order(Side::Buy, 100, 60);
    REQUIRE(buy.filled_quantity == 60);
    REQUIRE(fills.size() == 2);

    // `b` now fills first: `a` forfeited its queue position by growing.
    CHECK(fills[0].maker_order_id == b.order_id);
    CHECK(fills[0].quantity == 50);
    CHECK(fills[1].maker_order_id == a.order_id);
    CHECK(fills[1].quantity == 10);

    const auto a_remaining = book.order_quantity(a.order_id);
    REQUIRE(a_remaining.has_value());
    CHECK(*a_remaining == 70);
}

TEST_CASE("modify that changes price moves the order to the new level", "[engine][modify]") {
    std::vector<Fill> fills;
    OrderBook book = make_recording_book(fills);

    SECTION("non-marketable price change simply relocates the order") {
        const ExecutionResult a = book.add_limit_order(Side::Buy, 100, 50);

        const auto modify_result = book.modify_order(a.order_id, 105, 50);
        REQUIRE(modify_result.has_value());
        CHECK(modify_result->resting);
        CHECK(modify_result->remaining_quantity == 50);

        CHECK(book.quantity_at(Side::Buy, 100) == 0);
        CHECK(book.quantity_at(Side::Buy, 105) == 50);
        CHECK(book.best_bid() == Price{105});
    }

    SECTION("a price change that becomes marketable executes immediately") {
        const ExecutionResult maker = book.add_limit_order(Side::Sell, 110, 50);
        const ExecutionResult a = book.add_limit_order(Side::Buy, 100, 50);
        REQUIRE(fills.empty());  // 100 does not cross 110 yet

        const auto modify_result = book.modify_order(a.order_id, 110, 50);
        REQUIRE(modify_result.has_value());
        CHECK(modify_result->filled_quantity == 50);
        CHECK(modify_result->remaining_quantity == 0);
        CHECK_FALSE(modify_result->resting);

        REQUIRE(fills.size() == 1);
        CHECK(fills[0].maker_order_id == maker.order_id);
        CHECK(fills[0].taker_order_id == a.order_id);
        CHECK(fills[0].price == 110);
    }

    SECTION("modifying an unknown order id returns nullopt") {
        CHECK_FALSE(book.modify_order(424242, 100, 10).has_value());
    }
}

TEST_CASE("market order sweeps multiple price levels in price priority",
          "[engine][market]") {
    std::vector<Fill> fills;
    OrderBook book = make_recording_book(fills);

    book.add_limit_order(Side::Sell, 100, 20);
    book.add_limit_order(Side::Sell, 101, 30);
    const ExecutionResult far = book.add_limit_order(Side::Sell, 102, 50);

    const ExecutionResult market_buy = book.add_market_order(Side::Buy, 70);

    REQUIRE(market_buy.filled_quantity == 70);
    REQUIRE(market_buy.remaining_quantity == 0);
    REQUIRE_FALSE(market_buy.resting);

    REQUIRE(fills.size() == 3);
    CHECK(fills[0].price == 100);
    CHECK(fills[0].quantity == 20);
    CHECK(fills[1].price == 101);
    CHECK(fills[1].quantity == 30);
    CHECK(fills[2].price == 102);
    CHECK(fills[2].quantity == 20);

    // The best (cheapest) two levels are fully consumed; the third level
    // is only partially eaten into.
    CHECK(book.quantity_at(Side::Sell, 100) == 0);
    CHECK(book.quantity_at(Side::Sell, 101) == 0);
    CHECK(book.quantity_at(Side::Sell, 102) == 30);
    CHECK(book.best_ask() == Price{102});
    CHECK(book.order_quantity(far.order_id) == Quantity{30});
}

TEST_CASE("market order with insufficient book liquidity partially fills and drops the rest",
          "[engine][market]") {
    std::vector<Fill> fills;
    OrderBook book = make_recording_book(fills);

    book.add_limit_order(Side::Sell, 100, 20);

    const ExecutionResult market_buy = book.add_market_order(Side::Buy, 50);

    // Documented behavior: market orders never rest. When the book can't
    // cover the full requested quantity, whatever liquidity exists is
    // consumed and the unfilled remainder is dropped (treated as an
    // implicit cancel of the remainder), not queued for later.
    REQUIRE(market_buy.filled_quantity == 20);
    REQUIRE(market_buy.remaining_quantity == 30);
    REQUIRE_FALSE(market_buy.resting);

    REQUIRE(fills.size() == 1);
    CHECK(fills[0].quantity == 20);

    // The book is left completely empty on the ask side; the market
    // order's shortfall did not get queued anywhere.
    CHECK_FALSE(book.best_ask().has_value());
    CHECK(book.order_count() == 0);
}
