#include <benchmark/benchmark.h>

#include "pricing/black_scholes.hpp"

static void BM_BlackScholesCall(benchmark::State& state) {
    pricing::BlackScholesInputs in{
        /*spot=*/100.0,
        /*strike=*/100.0,
        /*rate=*/0.01,
        /*volatility=*/0.2,
        /*time_to_expiry=*/1.0,
    };

    for (auto _ : state) {
        benchmark::DoNotOptimize(pricing::black_scholes_call(in));
    }
}
BENCHMARK(BM_BlackScholesCall);

BENCHMARK_MAIN();
