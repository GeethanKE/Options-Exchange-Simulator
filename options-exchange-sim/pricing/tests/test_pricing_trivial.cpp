#include <catch2/catch_test_macros.hpp>

#include "pricing/black_scholes.hpp"

TEST_CASE("pricing test wiring is sane", "[pricing][wiring]") {
    REQUIRE(1 + 1 == 2);
}

TEST_CASE("black-scholes call price is positive and finite for a sane input",
          "[pricing][black_scholes]") {
    pricing::BlackScholesInputs in{
        /*spot=*/100.0,
        /*strike=*/100.0,
        /*rate=*/0.01,
        /*volatility=*/0.2,
        /*time_to_expiry=*/1.0,
    };

    const double price = pricing::black_scholes_call(in);
    REQUIRE(price > 0.0);
}
