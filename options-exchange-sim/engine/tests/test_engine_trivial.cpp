#include <catch2/catch_test_macros.hpp>

#include "engine/order_book.hpp"

TEST_CASE("engine test wiring is sane", "[engine][wiring]") {
    engine::OrderBook book("AAPL");

    REQUIRE(book.symbol() == "AAPL");
    REQUIRE(book.order_count() == 0);
    REQUIRE_FALSE(book.best_bid().has_value());
    REQUIRE_FALSE(book.best_ask().has_value());
    REQUIRE(1 + 1 == 2);
}
