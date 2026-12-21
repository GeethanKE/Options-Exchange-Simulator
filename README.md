# C++ limit order book

[Source](options-exchange-sim/engine/src/order_book.cpp) · [Interface](options-exchange-sim/engine/include/engine/order_book.hpp) · [Nine test cases](options-exchange-sim/engine/tests/test_order_book.cpp)

The book matches orders by price and then arrival time. Each side uses an ordered map of price levels with a FIFO list at each level. An order ID hash index stores list iterators. Cancellation takes expected O(log L) time for L price levels because the engine looks up the price level before removing the list entry.

## Mixed replay and regressions

[Benchmark report](reports/replay.md) · [Raw trials](reports/replay.csv) · [Replay source](options-exchange-sim/bench/replay.cpp) · [Regression tests](options-exchange-sim/engine/tests/test_regressions.cpp) · [CI](.github/workflows/engine.yml)

Replay 350,000 mixed messages at three depths. Every variant must match the complete ordered fill stream and restore the seeded depth before a trial is reported.

## Single-thread microbenchmark

Intel Xeon Platinum 8573C, Linux virtual environment, GCC 14.2.0, -std=c++20 -O3 -DNDEBUG. Each run alternates 500,000 sell limits with 500,000 fully matching market buys. At most one order rests at any time. The benchmark includes clock reads, excludes network I/O and measures neither cancellation latency nor deep-book performance.

| Run after warm-up | Orders/s | p50 (ns) | p99 (ns) |
|---|---:|---:|---:|
| 1 | 11,552,765 | 53 | 73 |
| 2 | 12,208,113 | 53 | 73 |
| 3 | 10,789,833 | 53 | 74 |
| 4 | 11,992,984 | 53 | 73 |
| 5 | 11,700,651 | 52 | 73 |
| Median | 11,700,651 | 53 | 73 |

## Reproduce

Save the code below as bench.cpp at the repository root. Run the following commands. Discard run 0. Output columns are run, orders/s, p50 ns and p99 ns.

    cd options-exchange-sim/engine
    g++ -std=c++20 -O3 -DNDEBUG -Iinclude src/order_book.cpp ../../bench.cpp -o bench
    ./bench

    #include "engine/order_book.hpp"
    #include <chrono>
    #include <algorithm>
    #include <vector>
    #include <iostream>
    using namespace engine;
    using Clock = std::chrono::steady_clock;
    int main(){
      constexpr int n=1000000;
      std::vector<long long> ns(n);
      for(int r=0;r<6;r++){
        OrderBook book("SIM");
        auto start=Clock::now();
        for(int i=0;i<n;i++){
          auto a=Clock::now();
          if(i%2==0)book.add_limit_order(Side::Sell,100+i/2%64,10);
          else if(book.add_market_order(Side::Buy,10).filled_quantity!=10)return 1;
          ns[i]=std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-a).count();
        }
        double sec=std::chrono::duration<double>(Clock::now()-start).count();
        if(book.order_count()!=0)return 2;
        std::sort(ns.begin(),ns.end());
        std::cout<<r<<" "<<(long long)(n/sec)<<" "<<ns[n/2-1]<<" "<<ns[n*99/100-1]<<"\n";
      }
    }
