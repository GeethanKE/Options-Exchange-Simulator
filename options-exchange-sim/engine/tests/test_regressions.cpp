#include "engine/order_book.hpp"
#include "engine/spsc_ring.hpp"
#include <catch2/catch_test_macros.hpp>

#include <limits>
#include <memory_resource>
#include <stdexcept>
#include <thread>
#include <vector>

namespace {
using namespace engine;
constexpr Side bid = Side::Buy, ask = Side::Sell;
struct Fixture {
    std::vector<Fill> fills;
    OrderBook book{"SIM"};
    Fixture() {
        book.set_trade_callback([this](const Fill& f) { fills.push_back(f); });
    }
    OrderId add(Side side, Price price = 100, Quantity qty = 10) {
        return book.add_limit_order(side, price, qty).order_id;
    }
    ExecutionResult take(Side side, Quantity qty = 10) {
        return book.add_market_order(side, qty);
    }
};
#define BOOK_CASE(name) TEST_CASE_METHOD(Fixture, name, "[engine][regression]")

BOOK_CASE("A zero limit price rejects without reserving an ID") {
    CHECK_THROWS_AS(add(bid, 0), std::invalid_argument);
    CHECK(add(bid) == 1);
}
BOOK_CASE("A negative limit cannot trade at a valid bid") {
    auto id = add(bid);
    CHECK_THROWS_AS(add(ask, -1), std::invalid_argument);
    CHECK(book.order_quantity(id) == 10);
}
BOOK_CASE("A zero limit quantity creates no level") {
    CHECK_THROWS_AS(add(ask, 100, 0), std::invalid_argument);
    CHECK_FALSE(book.best_ask());
}
BOOK_CASE("Negative size cannot reduce aggregate depth") {
    add(ask);
    CHECK_THROWS_AS(add(ask, 100, -5), std::invalid_argument);
    CHECK(book.quantity_at(ask, 100) == 10);
}
BOOK_CASE("An empty market buy reports the whole shortfall") {
    auto r = take(bid, 77);
    CHECK(r.filled_quantity == 0);
    CHECK(r.remaining_quantity == 77);
    CHECK_FALSE(r.resting);
}
BOOK_CASE("A sell market order cannot hit another ask") {
    auto id = add(ask);
    CHECK(take(ask).remaining_quantity == 10);
    CHECK(book.order_quantity(id) == 10);
}
BOOK_CASE("Zero market size is invalid even on an empty book") {
    CHECK_THROWS_AS(take(ask, 0), std::invalid_argument);
}
BOOK_CASE("Negative market size preserves the maker and emits no fill") {
    add(ask);
    CHECK_THROWS_AS(take(bid, -1), std::invalid_argument);
    CHECK(fills.empty());
    CHECK(book.order_count() == 1);
}
BOOK_CASE("A bad amendment price cannot remove a live bid") {
    auto id = add(bid);
    CHECK_THROWS_AS(book.modify_order(id, 0, 5), std::invalid_argument);
    CHECK(book.best_bid() == 100);
    CHECK(book.order_quantity(id) == 10);
}
BOOK_CASE("A zero amendment is not an implicit cancel") {
    auto id = add(ask);
    CHECK_THROWS_AS(book.modify_order(id, 102, 0), std::invalid_argument);
    CHECK(book.cancel_order(id));
}
BOOK_CASE("Amendment validation runs before an unknown ID lookup") {
    CHECK_THROWS_AS(book.modify_order(0, 1, -1), std::invalid_argument);
}
BOOK_CASE("Price improvement on a sell uses the maker bid") {
    add(bid, 110);
    add(ask, 90);
    REQUIRE(fills.size() == 1);
    CHECK(fills[0].price == 110);
    CHECK(fills[0].taker_side == ask);
}
BOOK_CASE("A market sell walks bids from highest to lowest") {
    add(bid, 99);
    add(bid, 102);
    take(ask, 13);
    REQUIRE(fills.size() == 2);
    CHECK(fills[0].price == 102);
    CHECK(fills[1].price == 99);
    CHECK(book.quantity_at(bid, 99) == 7);
}
BOOK_CASE("A buy stops before the next expensive ask and rests its residual") {
    add(ask, 99);
    add(ask, 101);
    auto id = add(bid, 100, 13);
    CHECK(book.best_ask() == 101);
    CHECK(book.best_bid() == 100);
    CHECK(book.order_quantity(id) == 3);
}
BOOK_CASE("A sell limit stops before a cheaper bid") {
    add(bid, 101);
    add(bid, 99);
    auto id = add(ask, 100, 15);
    CHECK(book.best_bid() == 99);
    CHECK(book.order_quantity(id) == 5);
    CHECK(book.best_ask() == 100);
}
BOOK_CASE("An exact sweep of two levels leaves the third untouched") {
    add(ask, 102);
    add(ask, 100);
    add(ask, 101);
    take(bid, 20);
    CHECK(book.best_ask() == 102);
    CHECK(book.order_count() == 1);
    CHECK(fills.size() == 2);
}
BOOK_CASE("Partial execution retains FIFO against a subsequent taker") {
    auto first = add(bid);
    add(bid);
    take(ask, 4);
    take(ask, 6);
    REQUIRE(fills.size() == 2);
    CHECK(fills[1].maker_order_id == first);
    CHECK(book.quantity_at(bid, 100) == 10);
}
BOOK_CASE("A resting residual can become the next maker") {
    add(bid);
    auto id = add(ask, 99, 11);
    take(bid, 1);
    REQUIRE(fills.size() == 2);
    CHECK(fills.back().maker_order_id == id);
    CHECK(fills.back().price == 99);
}
BOOK_CASE("Cancelling the middle of a FIFO preserves its neighbors") {
    auto a = add(ask), b = add(ask), c = add(ask);
    REQUIRE(book.cancel_order(b));
    take(bid, 20);
    REQUIRE(fills.size() == 2);
    CHECK(fills.front().maker_order_id == a);
    CHECK(fills.back().maker_order_id == c);
}
BOOK_CASE("Cancelling the head promotes the next bid") {
    auto a = add(bid), b = add(bid);
    REQUIRE(book.cancel_order(a));
    take(ask);
    REQUIRE(fills.size() == 1);
    CHECK(fills.front().maker_order_id == b);
}
BOOK_CASE("Cancelling a tail subtracts only its quantity") {
    auto a = add(bid), b = add(bid, 100, 2);
    REQUIRE(book.cancel_order(b));
    CHECK(book.quantity_at(bid, 100) == 10);
    CHECK(book.order_quantity(a) == 10);
}
BOOK_CASE("Cancelling a partially filled order removes only open size") {
    auto a = add(ask);
    add(ask);
    take(bid, 7);
    REQUIRE(book.cancel_order(a));
    CHECK(book.quantity_at(ask, 100) == 10);
}
BOOK_CASE("Cancelling the best ask reveals the next level") {
    auto a = add(ask, 99);
    add(ask, 101);
    REQUIRE(book.cancel_order(a));
    CHECK(book.best_ask() == 101);
}
BOOK_CASE("A fully executed order cannot be cancelled or revived") {
    auto id = add(bid);
    take(ask);
    CHECK_FALSE(book.cancel_order(id));
    CHECK_FALSE(book.modify_order(id, 100, 1));
}
BOOK_CASE("A market remainder has no cancellable identity") {
    add(bid);
    auto market = take(ask, 15);
    CHECK_FALSE(book.cancel_order(market.order_id));
    CHECK_FALSE(book.order_quantity(market.order_id));
}
BOOK_CASE("An unchanged bid keeps priority") {
    auto id = add(bid);
    add(bid);
    REQUIRE(book.modify_order(id, 100, 10));
    take(ask);
    REQUIRE(fills.size() == 1);
    CHECK(fills[0].maker_order_id == id);
}
BOOK_CASE("Growing a partial residual loses priority relative to current size") {
    auto a = add(bid), b = add(bid);
    take(ask, 8);
    REQUIRE(book.modify_order(a, 100, 4));
    take(ask);
    REQUIRE(fills.size() == 2);
    CHECK(fills.back().maker_order_id == b);
    CHECK(book.order_quantity(a) == 4);
}
BOOK_CASE("Shrinking a residual decrements the level by the delta") {
    auto a = add(ask);
    add(ask);
    take(bid, 4);
    REQUIRE(book.modify_order(a, 100, 3));
    CHECK(book.quantity_at(ask, 100) == 13);
}
BOOK_CASE("A repriced ask joins the tail of its destination level") {
    auto a = add(ask, 101), b = add(ask, 102);
    REQUIRE(book.modify_order(a, 102, 5));
    take(bid);
    REQUIRE(fills.size() == 1);
    CHECK(fills[0].maker_order_id == b);
    CHECK(book.best_ask() == 102);
}
BOOK_CASE("An amended ask trades first and rests the remainder under the same ID") {
    auto id = add(ask, 105);
    add(bid, 101, 3);
    auto r = book.modify_order(id, 99, 8);
    REQUIRE(r);
    CHECK(r->filled_quantity == 3);
    CHECK(book.order_quantity(id) == 5);
    CHECK(book.best_ask() == 99);
    CHECK(book.quantity_at(ask, 105) == 0);
}
BOOK_CASE("A bid can cross several asks on amendment") {
    auto a = add(bid, 90);
    add(ask, 101);
    add(ask, 102);
    REQUIRE(book.modify_order(a, 102, 20));
    REQUIRE(fills.size() == 2);
    CHECK(fills.back().taker_order_id == a);
    CHECK(book.order_count() == 0);
}
BOOK_CASE("Repeated repricing updates the cancellation index") {
    auto id = add(ask);
    REQUIRE(book.modify_order(id, 101, 2));
    REQUIRE(book.modify_order(id, 102, 4));
    CHECK(book.cancel_order(id));
    CHECK_FALSE(book.best_ask());
}
BOOK_CASE("Priority loss does not allocate a fresh external ID") {
    auto a = add(bid);
    REQUIRE(book.modify_order(a, 99, 11));
    CHECK(add(bid) == a + 1);
}
BOOK_CASE("Swept makers share a taker ID and have increasing event sequences") {
    add(ask);
    add(ask);
    auto r = take(bid, 20);
    REQUIRE(fills.size() == 2);
    CHECK(fills[0].taker_order_id == r.order_id);
    CHECK(fills[1].taker_order_id == r.order_id);
    CHECK(fills[0].sequence < fills[1].sequence);
}
BOOK_CASE("Replacing the callback disconnects the prior subscriber") {
    int events = 0;
    book.set_trade_callback([&](const Fill&) { ++events; });
    add(bid);
    take(ask);
    CHECK(events == 1);
    CHECK(fills.empty());
}
BOOK_CASE("Clearing the callback still applies executions") {
    book.set_trade_callback({});
    add(ask);
    CHECK(take(bid).filled_quantity == 10);
    CHECK(fills.empty());
}
BOOK_CASE("The maximum representable price crosses exactly") {
    const auto price = std::numeric_limits<Price>::max();
    add(ask, price);
    add(bid, price);
    REQUIRE(fills.size() == 1);
    CHECK(fills[0].price == price);
}
BOOK_CASE("Quantities above 32 bits are not truncated by matching") {
    const Quantity large = Quantity{1} << 40;
    add(bid, 100, large);
    CHECK(take(ask, large - 1).filled_quantity == large - 1);
    CHECK(book.quantity_at(bid, 100) == 1);
}
BOOK_CASE("Rehashing the order index preserves resting iterators") {
    auto id = add(ask);
    for (int i = 0; i < 2048; ++i) add(ask, 101 + i);
    REQUIRE(book.cancel_order(id));
    CHECK(book.best_ask() == 101);
}
BOOK_CASE("Moving a nonempty book preserves indexed orders") {
    auto id = add(ask);
    OrderBook moved(std::move(book));
    CHECK(moved.cancel_order(id));
    CHECK(moved.order_count() == 0);
}
TEST_CASE("Pool reuse cannot revive a stale ID", "[engine][pool]") {
    std::pmr::unsynchronized_pool_resource pool;
    OrderBook b("SIM", &pool);
    auto first = b.add_limit_order(bid, 100, 1);
    REQUIRE(b.cancel_order(first.order_id));
    auto second = b.add_limit_order(ask, 99, 7);
    CHECK_FALSE(b.cancel_order(first.order_id));
    CHECK(b.order_quantity(second.order_id) == 7);
}
TEST_CASE("An empty ring leaves the destination unchanged", "[engine][queue]") {
    replay::SpscRing<int, 2> q;
    int x = -1;
    CHECK_FALSE(q.try_pop(x));
    CHECK(x == -1);
}
TEST_CASE("Capacity one rejects overwrite until consumed", "[engine][queue]") {
    replay::SpscRing<int, 1> q;
    int x;
    REQUIRE(q.try_push(7));
    CHECK_FALSE(q.try_push(9));
    REQUIRE(q.try_pop(x));
    CHECK(x == 7);
    CHECK(q.try_push(9));
}
TEST_CASE("A non-power-of-two ring maintains FIFO across wraparound", "[engine][queue]") {
    replay::SpscRing<int, 3> q;
    int x;
    REQUIRE(q.try_push(0));
    for (int i = 1; i <= 20; ++i) {
        REQUIRE(q.try_push(i));
        REQUIRE(q.try_pop(x));
        CHECK(x == i - 1);
    }
}
TEST_CASE("Concurrent handoff delivers each sequence exactly once", "[engine][queue]") {
    replay::SpscRing<int, 31> q;
    std::thread producer([&] {
        for (int i = 0; i < 100000; ++i) while (!q.try_push(i)) {}
    });
    bool ordered = true;
    for (int i = 0; i < 100000; ++i) {
        int x;
        while (!q.try_pop(x)) {}
        ordered &= x == i;
    }
    producer.join();
    CHECK(ordered);
}
} // namespace
