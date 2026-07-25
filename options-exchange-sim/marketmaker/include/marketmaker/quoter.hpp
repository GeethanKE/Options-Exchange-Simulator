#pragma once

#include "pricing/black_scholes.hpp"

namespace marketmaker {

struct Quote {
    double bid;
    double ask;
};

// Minimal placeholder quoter: widens a theoretical price by a fixed
// half-spread. Real inventory/skew logic to be added later.
class Quoter {
public:
    explicit Quoter(double half_spread);

    Quote quote(const pricing::BlackScholesInputs& in) const;

private:
    double half_spread_;
};

}  // namespace marketmaker
