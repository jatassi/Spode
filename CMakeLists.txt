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

add_subdirectory(src)
add_subdirectory(apps/spode)
add_subdirectory(apps/dbpf-roundtrip)
add_subdirectory(apps/prop-roundtrip)

include(CTest)
if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
add_subdirectory(harness/tape)
