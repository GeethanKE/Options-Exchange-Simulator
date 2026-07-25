#pragma once

namespace pricing {

struct BlackScholesInputs {
    double spot;          // underlying price
    double strike;        // strike price
    double rate;           // risk-free rate (annualized, continuous)
    double volatility;     // annualized volatility
    double time_to_expiry; // in years
};

// Standard normal CDF.
double norm_cdf(double x);

// European call price under Black-Scholes.
double black_scholes_call(const BlackScholesInputs& in);

// European put price under Black-Scholes.
double black_scholes_put(const BlackScholesInputs& in);

}  // namespace pricing
