add_library(pricing
  src/black_scholes.cpp
)

target_include_directories(pricing PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>
)

target_compile_features(pricing PUBLIC cxx_std_20)

if(OES_BUILD_TESTS)
  add_subdirectory(tests)
endif()
