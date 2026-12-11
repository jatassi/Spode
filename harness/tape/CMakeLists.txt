# Builds on its own (cmake -S harness/tape -B build) or under a parent project
# through add_subdirectory.
cmake_minimum_required(VERSION 3.20)
if(NOT DEFINED PROJECT_NAME)
  project(spode_tape LANGUAGES CXX)
  enable_testing()
endif()

add_library(spode_tape STATIC tape.cpp)
target_compile_features(spode_tape PUBLIC cxx_std_17)
target_include_directories(spode_tape PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_executable(spode_tape_test tape_test.cpp)
target_link_libraries(spode_tape_test PRIVATE spode_tape)
add_test(NAME spode_tape_test COMMAND spode_tape_test)
