add_library(kodat_hdf5 INTERFACE)
add_library(kodat::hdf5 ALIAS kodat_hdf5)
target_include_directories(kodat_hdf5
  INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
    ${HDF5_INCLUDE_DIRS}
)
target_link_libraries(kodat_hdf5 INTERFACE kodat::schema ${HDF5_LIBRARIES})
target_compile_features(kodat_hdf5 INTERFACE cxx_std_20)
