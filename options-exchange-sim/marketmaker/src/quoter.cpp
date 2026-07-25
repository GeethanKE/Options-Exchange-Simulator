#include "marketmaker/quoter.hpp"

namespace marketmaker {

Quoter::Quoter(double half_spread) : half_spread_(half_spread) {}

Quote Quoter::quote(const pricing::BlackScholesInputs& in) const {
    const double theo = pricing::black_scholes_call(in);
    return Quote{theo - half_spread_, theo + half_spread_};
}

}  // namespace marketmaker
