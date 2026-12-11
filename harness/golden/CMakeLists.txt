add_library(spode_golden STATIC golden.cpp)
target_include_directories(spode_golden PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(spode_golden PRIVATE spode_tape spode_warnings)

if(BUILD_TESTING)
  add_executable(spode_golden_test golden_test.cpp)
  target_link_libraries(spode_golden_test PRIVATE spode_golden spode_tape spode_warnings)
  add_test(NAME golden COMMAND spode_golden_test)
endif()
