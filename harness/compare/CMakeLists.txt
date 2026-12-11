add_library(spode_compare STATIC image.cpp)
target_include_directories(spode_compare PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(spode_compare PRIVATE spode_warnings)

if(BUILD_TESTING)
  add_executable(spode_compare_image_test image_test.cpp)
  target_link_libraries(spode_compare_image_test PRIVATE spode_compare spode_warnings)
  add_test(NAME compare_image COMMAND spode_compare_image_test)
endif()
