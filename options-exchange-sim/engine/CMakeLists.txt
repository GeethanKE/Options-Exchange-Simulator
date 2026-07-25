add_library(engine
  src/order_book.cpp
)

target_include_directories(engine PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>
)

target_compile_features(engine PUBLIC cxx_std_20)

if(OES_BUILD_TESTS)
  add_subdirectory(tests)
endif()
