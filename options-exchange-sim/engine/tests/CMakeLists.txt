add_executable(engine_tests
  test_engine_trivial.cpp
  test_order_book.cpp
)

target_link_libraries(engine_tests PRIVATE
  engine
  Catch2::Catch2WithMain
)

catch_discover_tests(engine_tests)
