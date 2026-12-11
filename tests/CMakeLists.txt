add_executable(spode_version_test version_test.cpp)
target_link_libraries(spode_version_test PRIVATE spode_core spode_warnings)
add_test(NAME version COMMAND spode_version_test "${PROJECT_VERSION}")

foreach(name dbpf name_hash refpack)
  add_executable(spode_${name}_test formats/${name}_test.cpp)
  target_link_libraries(spode_${name}_test PRIVATE spode_core spode_warnings)
  add_test(NAME ${name} COMMAND spode_${name}_test)
endforeach()

add_test(NAME app_runs COMMAND spode)
set_tests_properties(app_runs PROPERTIES PASS_REGULAR_EXPRESSION "^Spode ${PROJECT_VERSION}\n$")

# Proves the pull request guard rejects EA files. It runs the guard from this
# checkout against throwaway repositories; it does not replace the guard workflow.
find_package(Python3 COMPONENTS Interpreter)
find_program(GIT_EXECUTABLE git)
if(Python3_FOUND AND GIT_EXECUTABLE)
  add_test(NAME guard_blocks_ea_files
           COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/guard/test_guard.py
                   ${PROJECT_SOURCE_DIR}/tools/guard/guard.py)
else()
  message(WARNING "Python 3 or git not found: the guard test is not registered")
endif()
