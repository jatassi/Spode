add_library(spode_tape STATIC tape.cpp)
target_include_directories(spode_tape PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(spode_tape PRIVATE spode_warnings)

if(BUILD_TESTING)
  add_executable(spode_tape_test tape_test.cpp)
  target_link_libraries(spode_tape_test PRIVATE spode_tape spode_warnings)
  add_test(NAME tape COMMAND spode_tape_test)
endif()
