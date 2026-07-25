#include "pricing/black_scholes.hpp"

#include <cmath>

namespace pricing {

double norm_cdf(double x) {
    return 0.5 * std::erfc(-x / std::sqrt(2.0));
}

namespace {

struct D1D2 {
    double d1;
    double d2;
};

D1D2 compute_d1_d2(const BlackScholesInputs& in) {
    const double sqrt_t = std::sqrt(in.time_to_expiry);
    const double d1 = (std::log(in.spot / in.strike) +
                        (in.rate + 0.5 * in.volatility * in.volatility) * in.time_to_expiry) /
                       (in.volatility * sqrt_t);
    const double d2 = d1 - in.volatility * sqrt_t;
    return {d1, d2};
}

}  // namespace

double black_scholes_call(const BlackScholesInputs& in) {
    const auto [d1, d2] = compute_d1_d2(in);
    return in.spot * norm_cdf(d1) -
           in.strike * std::exp(-in.rate * in.time_to_expiry) * norm_cdf(d2);
}

double black_scholes_put(const BlackScholesInputs& in) {
    const auto [d1, d2] = compute_d1_d2(in);
    return in.strike * std::exp(-in.rate * in.time_to_expiry) * norm_cdf(-d2) -
           in.spot * norm_cdf(-d1);
}

}  // namespace pricing
