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

# The round-trip tool, run on packages that a helper writes into the build tree.
add_executable(spode_make_sample_packages formats/make_sample_packages.cpp)
target_link_libraries(spode_make_sample_packages PRIVATE spode_core spode_warnings)
set(sample_packages ${CMAKE_CURRENT_BINARY_DIR}/sample-packages)
add_test(NAME dbpf_roundtrip_samples COMMAND spode_make_sample_packages ${sample_packages})
set_tests_properties(dbpf_roundtrip_samples PROPERTIES FIXTURES_SETUP sample_packages)
add_test(NAME dbpf_roundtrip_good COMMAND spode-dbpf-roundtrip --recompress ${sample_packages}/good)
set_tests_properties(dbpf_roundtrip_good PROPERTIES FIXTURES_REQUIRED sample_packages PASS_REGULAR_EXPRESSION
  "ok    a.package: 2 entries\nok    nested/B.PACKAGE: 2 entries\n\npackages: 2, byte-identical after rewrite: 2\nentries: 4, compressed: 2, failed to decode: 0\n.*identically: 2\n.*RESULT: pass\n$")
add_test(NAME dbpf_roundtrip_good_exit_code COMMAND spode-dbpf-roundtrip ${sample_packages}/good/a.package)
set_tests_properties(dbpf_roundtrip_good_exit_code PROPERTIES FIXTURES_REQUIRED sample_packages)
set(report_trailing "wrote 176 bytes, the file has 177 .index at 112, 0 resources not in index order after the header.\n")
set(report_shifted "first difference at offset 64 .index at 113, 2 resources not in index order after the header.\n")
set(report_corrupt "2 entries; 1 resources fail to decode\n\npackages: 1, byte-identical after rewrite: 1\n")
set(report_garbage "0 entries; dbpf: the file is too short for a header\n")
foreach(case trailing shifted corrupt garbage)
  add_test(NAME dbpf_roundtrip_${case} COMMAND spode-dbpf-roundtrip ${sample_packages}/${case})
  set_tests_properties(dbpf_roundtrip_${case} PROPERTIES FIXTURES_REQUIRED sample_packages WILL_FAIL TRUE)
  add_test(NAME dbpf_roundtrip_${case}_report COMMAND spode-dbpf-roundtrip ${sample_packages}/${case})
  set_tests_properties(dbpf_roundtrip_${case}_report PROPERTIES FIXTURES_REQUIRED sample_packages
    PASS_REGULAR_EXPRESSION "FAIL  a.package: .*${report_${case}}.*RESULT: fail\n$")
endforeach()
