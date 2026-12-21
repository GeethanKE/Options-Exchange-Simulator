add_library(engine
  src/order_book.cpp
)

target_include_directories(engine PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>
)

target_compile_features(engine PUBLIC cxx_std_20)

find_package(Threads REQUIRED)
if(OES_BUILD_TESTS)
  add_subdirectory(tests)
endif()

add_executable(replay ../bench/replay.cpp)
target_link_libraries(replay PRIVATE engine Threads::Threads)
if(OES_BUILD_TESTS)
  add_test(NAME replay_parity COMMAND replay --check)
  set_tests_properties(replay_parity PROPERTIES TIMEOUT 60)
endif()
