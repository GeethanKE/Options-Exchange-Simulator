add_executable(pricing_bench
  bench_pricing.cpp
)

target_link_libraries(pricing_bench PRIVATE
  pricing
  benchmark::benchmark
)
