cmake_minimum_required(VERSION 3.25)
project(Spode VERSION 0.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(SPODE_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

# Link this to every Spode target so they share one set of warnings.
add_library(spode_warnings INTERFACE)
if(MSVC)
  target_compile_options(spode_warnings INTERFACE /W4 /permissive- $<$<BOOL:${SPODE_WARNINGS_AS_ERRORS}>:/WX>)
else()
  target_compile_options(spode_warnings INTERFACE -Wall -Wextra -Wpedantic $<$<BOOL:${SPODE_WARNINGS_AS_ERRORS}>:-Werror>)
endif()

# zlib, for PNG image data and the creation data the game hides in PNGs. The
# system's copy is used if there is one; otherwise the source is downloaded and
# built with Spode.
find_package(ZLIB)
if(NOT ZLIB_FOUND)
  include(FetchContent)
  set(ZLIB_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(zlib
    URL https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz
    URL_HASH SHA256=9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23)
  FetchContent_MakeAvailable(zlib)
  target_include_directories(zlibstatic INTERFACE ${zlib_SOURCE_DIR} ${zlib_BINARY_DIR})
  add_library(ZLIB::ZLIB ALIAS zlibstatic)
endif()

list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)
include(Dawn)
include(SDL3)

add_subdirectory(src)
add_subdirectory(apps/spode)
add_subdirectory(apps/rw4-roundtrip)
add_subdirectory(apps/rw4-info)
add_subdirectory(apps/dbpf-roundtrip)
add_subdirectory(apps/prop-roundtrip)
add_subdirectory(apps/spui)
add_subdirectory(apps/creation-roundtrip)
add_subdirectory(apps/smt-roundtrip)
add_subdirectory(apps/shader-translate)

include(CTest)
if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
add_subdirectory(harness/tape)
add_subdirectory(harness/golden)
add_subdirectory(harness/judge)
add_subdirectory(harness/compare)
