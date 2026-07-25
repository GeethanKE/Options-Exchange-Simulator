add_executable(pricing_tests
  test_pricing_trivial.cpp
)

target_link_libraries(pricing_tests PRIVATE
  pricing
  Catch2::Catch2WithMain
)

catch_discover_tests(pricing_tests)
