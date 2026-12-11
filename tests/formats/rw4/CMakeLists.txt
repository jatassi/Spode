add_executable(spode_rw4_test rw4_test.cpp)
target_link_libraries(spode_rw4_test PRIVATE spode_core spode_warnings)
add_test(NAME rw4 COMMAND spode_rw4_test)
add_executable(spode_rw4_objects_test rw4_objects_test.cpp)
target_link_libraries(spode_rw4_objects_test PRIVATE spode_core spode_warnings)
add_test(NAME rw4_objects COMMAND spode_rw4_objects_test)

# The RW4 round-trip tool, run on packages that a helper writes into the build tree.
add_executable(spode_make_sample_rw4_packages make_sample_rw4_packages.cpp)
target_link_libraries(spode_make_sample_rw4_packages PRIVATE spode_core spode_warnings)
set(samples ${CMAKE_CURRENT_BINARY_DIR}/sample-packages)
add_test(NAME rw4_roundtrip_samples COMMAND spode_make_sample_rw4_packages ${samples})
set_tests_properties(rw4_roundtrip_samples PROPERTIES FIXTURES_SETUP rw4_samples)

add_test(NAME rw4_roundtrip_good COMMAND spode-rw4-roundtrip ${samples}/good)
set_tests_properties(rw4_roundtrip_good PROPERTIES FIXTURES_REQUIRED rw4_samples PASS_REGULAR_EXPRESSION
  "^ok    a.package: 2 RW4 files\nok    nested/B.PACKAGE: 2 RW4 files\n\npackages: 2, RW4 files: 4, byte-identical after rewrite: 4\nkind 0x00000001: 2 files\nkind 0x04000000: 2 files\nsection type 0x00010030: 4 sections, 728 bytes\nsection type 0x00020003: 2 sections, 64 bytes\nsection type 0x00020005: 2 sections, 4 bytes\nsection type 0x0002000b: 2 sections, 10 bytes\nsub-references: 2\nRESULT: pass\n$")
add_test(NAME rw4_roundtrip_good_exit_code COMMAND spode-rw4-roundtrip ${samples}/good/a.package)
set_tests_properties(rw4_roundtrip_good_exit_code PROPERTIES FIXTURES_REQUIRED rw4_samples)

# A "." stands for each semicolon in these reports: a semicolon would split the expression into a list.
set(report_bad "^FAIL  a.package: 2 RW4 files, 1 failed. first failure: instance 0x000000a0, rw4: the header or the layout differs from what the writer produces\n\npackages: 1, RW4 files: 2, byte-identical after rewrite: 1\nkind 0x04000000: 1 files\n")
# A package that cannot be read is a failure, not an absence of RW4 files.
set(report_garbage "^FAIL  a.package: 0 RW4 files. dbpf: the file is too short for a header\n")
foreach(case bad garbage)
  add_test(NAME rw4_roundtrip_${case} COMMAND spode-rw4-roundtrip ${samples}/${case})
  set_tests_properties(rw4_roundtrip_${case} PROPERTIES FIXTURES_REQUIRED rw4_samples WILL_FAIL TRUE)
  add_test(NAME rw4_roundtrip_${case}_report COMMAND spode-rw4-roundtrip ${samples}/${case})
  set_tests_properties(rw4_roundtrip_${case}_report PROPERTIES FIXTURES_REQUIRED rw4_samples
    PASS_REGULAR_EXPRESSION "${report_${case}}.*RESULT: fail\n$")
endforeach()

add_test(NAME rw4_roundtrip_none COMMAND spode-rw4-roundtrip ${samples}/none)
set_tests_properties(rw4_roundtrip_none PROPERTIES FIXTURES_REQUIRED rw4_samples PASS_REGULAR_EXPRESSION
  "^ok    a.package: 0 RW4 files\n\npackages: 1, RW4 files: 0, byte-identical after rewrite: 0\nsub-references: 0\nno RW4 files found\n$")
add_test(NAME rw4_roundtrip_none_exit_code COMMAND spode-rw4-roundtrip ${samples}/none)
set_tests_properties(rw4_roundtrip_none_exit_code PROPERTIES FIXTURES_REQUIRED rw4_samples WILL_FAIL TRUE)
