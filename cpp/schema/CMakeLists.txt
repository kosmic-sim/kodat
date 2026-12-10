add_library(kodat_schema INTERFACE)
add_library(kodat::schema ALIAS kodat_schema)
target_include_directories(kodat_schema
  INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_compile_features(kodat_schema INTERFACE cxx_std_20)
