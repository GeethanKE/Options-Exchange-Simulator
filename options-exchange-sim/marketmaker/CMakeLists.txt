add_library(marketmaker
  src/quoter.cpp
)

target_include_directories(marketmaker PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>
)

target_link_libraries(marketmaker PUBLIC
  engine
  pricing
)

target_compile_features(marketmaker PUBLIC cxx_std_20)
