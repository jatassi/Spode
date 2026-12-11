add_library(spode_judge STATIC judge.cpp)
target_include_directories(spode_judge PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(spode_judge PUBLIC spode_golden PRIVATE spode_warnings)

add_executable(spode-judge main.cpp)
target_link_libraries(spode-judge PRIVATE spode_judge spode_warnings)

if(BUILD_TESTING)
  add_executable(spode_judge_test judge_test.cpp)
  target_link_libraries(spode_judge_test PRIVATE spode_judge spode_tape spode_warnings)
  add_test(NAME judge COMMAND spode_judge_test)
endif()
