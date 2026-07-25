# options-exchange-sim

C++20 simulation of an options exchange: matching engine, pricing
library, and a simple market maker.

## Layout

- `engine/` — order book / matching engine
- `pricing/` — option pricing models (Black-Scholes, etc.)
- `marketmaker/` — quoting logic built on top of engine + pricing
- `bench/` — Google Benchmark perf tests
- `python/` — Python tooling / future bindings (not built by CMake)

## Build & test

```bash
cmake -S . -B build
cmake --build build -j
ctest --test-dir build --output-on-failure
```

## Benchmarks

```bash
cmake --build build --target pricing_bench -j
./build/bench/pricing_bench
```

## Build options

- `OES_BUILD_TESTS` (default `ON`) — fetch Catch2 and build the `*_tests` targets
- `OES_BUILD_BENCH` (default `ON`) — fetch Google Benchmark and build `bench/`
