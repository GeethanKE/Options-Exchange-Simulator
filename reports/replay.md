# Mixed order-book replay

On an Apple M4 with 10 CPU cores and 16 GiB RAM, the pooled single writer was fastest at all three depths. At 1,024 price levels per side it processed 23.32 million messages/s, 37% more than direct matching. Queuing increased tail latency even when throughput was similar. These are local synthetic loads with no network, persistence or gateway parsing.

## Median of five trials

Each cell gives **million messages/s · p99 nanoseconds**. Latency begins at submission and ends after the engine returns. Queued measurements include waiting for space and service. Throughput includes timestamping, recording fills and starting and joining the producer. Setup, generation, sorting and comparison are excluded.

| Levels per side | Direct | Direct with pool | Queue | Queue with pool |
| ---: | ---: | ---: | ---: | ---: |
| 1 | 22.05 · 83 | 28.48 · 42 | 16.10 · 3,541 | 15.58 · 3,083 |
| 64 | 19.33 · 84 | 26.85 · 42 | 17.18 · 4,834 | 15.55 · 3,250 |
| 1,024 | 17.03 · 84 | 23.32 · 84 | 15.55 · 5,500 | 17.50 · 4,125 |

[All 60 trials](replay.csv) use Apple Clang 21.0.0 on macOS arm64 with CMake Release, `-O3 -DNDEBUG -std=gnu++20`. Clock granularity is visible at 42–84 ns. The earlier alternating one-order benchmark used a different machine and workload.

## What ran

Each trial starts with one order at every seeded level. A deterministic seven-message cycle rotates through those levels, replacing one order. Inside the spread it adds a pair, grows or shrinks the first, sweeps 13 units and cancels the residual. Both sides trade. There are 150,000 adds (42.86%), 100,000 cancels (28.57%), 50,000 amendments (14.29%) and 50,000 market orders (14.29%) producing 100,000 fills. The depth changes briefly during each cycle. Fills hit the inside pair, so the test exercises deep-level maintenance more than long sweeps.

The baseline uses the new/delete memory resource. Pooling applies to levels, FIFO nodes and the ID index. In queued modes a producer feeds a 64-slot single-producer, single-consumer ring. Only the consumer accesses the book. The harness compares maker, taker, price, size, side and sequence in order against an untimed direct reference, checks execution outcomes and final depth, warms each variant, rotates run order and rejects any mismatched trial. Thread placement and machine load were uncontrolled.

## Reproduce from the repository root

```sh
cmake -S options-exchange-sim -B build -DCMAKE_BUILD_TYPE=Release -DOES_BUILD_BENCH=OFF
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure --timeout 60
build/engine/replay --check
build/engine/replay > trials.csv
```

The standalone replay needs no Google Benchmark dependency. For AddressSanitizer and UndefinedBehaviorSanitizer, use the [CI flags](../.github/workflows/engine.yml) in a fresh build directory. The suite includes 45 new cases covering validation, crossing, priority, cancellation, callbacks, iterator stability, pooled reuse and concurrent handoff.
