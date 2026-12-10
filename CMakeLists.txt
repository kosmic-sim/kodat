cmake_minimum_required(VERSION 3.24)
project(kodat VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(KODAT_BUILD_HDF5 "Build C++20 HDF5 storage library (requires HDF5)" ON)
option(KODAT_BUILD_TESTS "Build Kodat C++ tests" ON)

add_subdirectory(cpp/schema)

if(KODAT_BUILD_HDF5)
  find_package(HDF5 COMPONENTS C)
  if(HDF5_FOUND)
    add_subdirectory(cpp/hdf5)
  else()
    message(STATUS "HDF5 C library not found; building header-only kodat::schema only.")
  endif()
endif()

if(KODAT_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests/cpp)
endif()
