cmake_minimum_required(VERSION 3.20)
project(options-exchange-sim LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(OES_BUILD_TESTS "Build unit tests (Catch2)" ON)
option(OES_BUILD_BENCH "Build benchmarks (Google Benchmark)" ON)

include(FetchContent)

# ---------------------------------------------------------------------------
# Catch2 (tests)
# ---------------------------------------------------------------------------
if(OES_BUILD_TESTS)
  FetchContent_Declare(
    Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG        b5373dadca40b7edc8570cf9470b9b1cb1934d40 # v3.5.4
  )
  FetchContent_MakeAvailable(Catch2)
  list(APPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")
  include(CTest)
  include(Catch)
  enable_testing()
endif()

# ---------------------------------------------------------------------------
# Google Benchmark (perf tests)
# ---------------------------------------------------------------------------
if(OES_BUILD_BENCH)
  set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
  set(BENCHMARK_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
  set(BENCHMARK_ENABLE_WERROR OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(
    googlebenchmark
    GIT_REPOSITORY https://github.com/google/benchmark.git
    GIT_TAG        v1.8.4
  )
  FetchContent_MakeAvailable(googlebenchmark)
endif()

# ---------------------------------------------------------------------------
# Project components
# ---------------------------------------------------------------------------
add_subdirectory(engine)
add_subdirectory(pricing)
add_subdirectory(marketmaker)

if(OES_BUILD_BENCH)
  add_subdirectory(bench)
endif()

# python/ holds Python tooling (e.g. future pybind11 bindings, analysis
# scripts) and is intentionally not wired into the CMake build graph.
