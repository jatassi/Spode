add_executable(spode_version_test version_test.cpp)
target_link_libraries(spode_version_test PRIVATE spode_core spode_warnings)
add_test(NAME version COMMAND spode_version_test "${PROJECT_VERSION}")

foreach(name creation_data creation_png dbpf material_links name_hash png prop refpack shader_fragments shader_package)
  add_executable(spode_${name}_test formats/${name}_test.cpp)
  target_link_libraries(spode_${name}_test PRIVATE spode_core spode_warnings)
  add_test(NAME ${name} COMMAND spode_${name}_test)
endforeach()

add_test(NAME app_runs COMMAND spode --version)
set_tests_properties(app_runs PROPERTIES PASS_REGULAR_EXPRESSION "^Spode ${PROJECT_VERSION}\n$")

# Apart from the list above, which every new format changes, so that pull requests in flight do not collide on it.
add_executable(spode_spui_test formats/spui_test.cpp)
target_link_libraries(spode_spui_test PRIVATE spode_core spode_warnings)
add_test(NAME spui COMMAND spode_spui_test)
add_executable(spode_spui_dump_test formats/spui_dump_test.cpp)
target_link_libraries(spode_spui_dump_test PRIVATE spode_core spode_warnings)
add_test(NAME spui_dump COMMAND spode_spui_dump_test)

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

# The creator work list's rules, on a hand-made graph (the real graph is private).
if(Python3_FOUND)
  add_test(NAME creator_list_rules
           COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/workgraph/test_creator_list.py
                   ${PROJECT_SOURCE_DIR}/tools/workgraph/creator-list.py)
endif()

add_executable(spode_compare_buffer_test formats/compare_buffer_test.cpp)
target_include_directories(spode_compare_buffer_test PRIVATE ${PROJECT_SOURCE_DIR}/apps/dbpf-roundtrip)
target_link_libraries(spode_compare_buffer_test PRIVATE spode_warnings)
add_test(NAME compare_buffer COMMAND spode_compare_buffer_test)

add_executable(spode_rw4_test formats/rw4_test.cpp)
target_link_libraries(spode_rw4_test PRIVATE spode_core spode_warnings)
add_test(NAME rw4 COMMAND spode_rw4_test)

# The round-trip tool, run on packages that a helper writes into the build tree.
add_executable(spode_make_sample_packages formats/make_sample_packages.cpp)
target_link_libraries(spode_make_sample_packages PRIVATE spode_core spode_warnings)
set(sample_packages ${CMAKE_CURRENT_BINARY_DIR}/sample-packages)
add_test(NAME dbpf_roundtrip_samples COMMAND spode_make_sample_packages ${sample_packages})
set_tests_properties(dbpf_roundtrip_samples PROPERTIES FIXTURES_SETUP sample_packages)
add_test(NAME dbpf_roundtrip_good COMMAND spode-dbpf-roundtrip --recompress ${sample_packages}/good)
set_tests_properties(dbpf_roundtrip_good PROPERTIES FIXTURES_REQUIRED sample_packages PASS_REGULAR_EXPRESSION
  "ok    a.package: 2 entries\nok    nested/B.PACKAGE: 2 entries\nok    reordered.package: 2 entries, 7 unused bytes\n\npackages: 3, byte-identical after rewrite: 3\nentries: 6, compressed: 3, failed to decode: 0\n.*carried over as they are: 7 in 1 packages\n.*identically: 3\n.*RESULT: pass\n$")
add_test(NAME dbpf_roundtrip_good_exit_code COMMAND spode-dbpf-roundtrip ${sample_packages}/good/a.package)
set_tests_properties(dbpf_roundtrip_good_exit_code PROPERTIES FIXTURES_REQUIRED sample_packages)
set(report_trailing "wrote 176 bytes, the file has 177\n")
# A "." stands for each semicolon in these reports: a semicolon would split the expression into a list.
set(report_corrupt "2 entries. 1 resources fail to decode\n\npackages: 1, byte-identical after rewrite: 1\n")
set(report_garbage "0 entries. dbpf: the file is too short for a header\n")
foreach(case trailing corrupt garbage)
  add_test(NAME dbpf_roundtrip_${case} COMMAND spode-dbpf-roundtrip ${sample_packages}/${case})
  set_tests_properties(dbpf_roundtrip_${case} PROPERTIES FIXTURES_REQUIRED sample_packages WILL_FAIL TRUE)
  add_test(NAME dbpf_roundtrip_${case}_report COMMAND spode-dbpf-roundtrip ${sample_packages}/${case})
  set_tests_properties(dbpf_roundtrip_${case}_report PROPERTIES FIXTURES_REQUIRED sample_packages
    PASS_REGULAR_EXPRESSION "FAIL  a.package: .*${report_${case}}.*RESULT: fail\n$")
endforeach()

# The PROP round-trip tool, on packages from the same helper.
add_test(NAME prop_roundtrip_good COMMAND spode-prop-roundtrip ${sample_packages}/props-good)
set_tests_properties(prop_roundtrip_good PROPERTIES FIXTURES_REQUIRED sample_packages PASS_REGULAR_EXPRESSION
  "^ok    a.package: 2 PROP files\n\npackages: 1, PROP files: 2, byte-identical after rewrite: 2\nproperties: 4\ntype 0x09: 0 single, 2 arrays holding 200 values\ntype 0x20: 2 single, 0 arrays holding 0 values\nflags 0x0000: 2 properties\nflags 0x001c: 2 properties\nRESULT: pass\n$")
add_test(NAME prop_roundtrip_good_exit_code COMMAND spode-prop-roundtrip ${sample_packages}/props-good/a.package)
set_tests_properties(prop_roundtrip_good_exit_code PROPERTIES FIXTURES_REQUIRED sample_packages)
add_test(NAME prop_roundtrip_bad COMMAND spode-prop-roundtrip ${sample_packages}/props-bad)
set_tests_properties(prop_roundtrip_bad PROPERTIES FIXTURES_REQUIRED sample_packages WILL_FAIL TRUE)
add_test(NAME prop_roundtrip_bad_report COMMAND spode-prop-roundtrip ${sample_packages}/props-bad)
set_tests_properties(prop_roundtrip_bad_report PROPERTIES FIXTURES_REQUIRED sample_packages PASS_REGULAR_EXPRESSION
  # The "." after "failed" stands for a semicolon, which would split the expression into a list.
  "^FAIL  a.package: 2 PROP files, 1 failed. first failure: instance 0xa0, prop: the file ends inside a property\n\npackages: 1, PROP files: 2, byte-identical after rewrite: 1\n.*RESULT: fail\n$")
add_test(NAME prop_roundtrip_no_prop_files COMMAND spode-prop-roundtrip ${sample_packages}/good)
set_tests_properties(prop_roundtrip_no_prop_files PROPERTIES FIXTURES_REQUIRED sample_packages PASS_REGULAR_EXPRESSION
  "no PROP files found\n$")
add_test(NAME prop_roundtrip_no_prop_files_exit_code COMMAND spode-prop-roundtrip ${sample_packages}/good)
set_tests_properties(prop_roundtrip_no_prop_files_exit_code PROPERTIES FIXTURES_REQUIRED sample_packages WILL_FAIL TRUE)
# A package that cannot be read is a failure, not an absence of PROP files.
add_test(NAME prop_roundtrip_garbage_report COMMAND spode-prop-roundtrip ${sample_packages}/garbage)
set_tests_properties(prop_roundtrip_garbage_report PROPERTIES FIXTURES_REQUIRED sample_packages PASS_REGULAR_EXPRESSION
  "^FAIL  a.package: 0 PROP files. dbpf: the file is too short for a header\n.*RESULT: fail\n$")

# The creation round-trip tool, on packages and loose PNGs from the same helper.
add_test(NAME creation_roundtrip_good COMMAND spode-creation-roundtrip ${sample_packages}/creations-good)
set_tests_properties(creation_roundtrip_good PROPERTIES FIXTURES_REQUIRED sample_packages PASS_REGULAR_EXPRESSION
  "^ok    a.package: 2 creations\nok    foreign.png: 0 creations\nok    loose.PNG: 1 creations\n\nfiles: 3, PNGs: 7\nnot creations: 2 not 128x128 RGBA PNGs, 1 with chunks the game does not write, 1 with no creation data\ncreations: 3, byte-identical after decode and re-encode: 3\n128x128 RGBA PNGs that failed to decode or to come back identical: 0\ndata hidden in the pixels: 2, in a chunk: 1, cut off .image only.: 0\nheader version 5: 2\nheader version 6: 1\ntype 0x00001234: 3\nRESULT: pass\n$")
add_test(NAME creation_roundtrip_good_exit_code COMMAND spode-creation-roundtrip ${sample_packages}/creations-good/loose.PNG)
set_tests_properties(creation_roundtrip_good_exit_code PROPERTIES FIXTURES_REQUIRED sample_packages)
# Three ways to fail: a header the reader refuses, a PNG that cannot be read, and a creation that decodes
# but is not written back with the same bytes.
set(creation_bad_report "^FAIL  a.package: 2 creations, 1 failed. first failure: instance 0xc0, creation data: only versions 5 and 6 are supported\n\nfiles: 1, PNGs: 5\n.*\ncreations: 2, byte-identical after decode and re-encode: 1\n128x128 RGBA PNGs that failed to decode or to come back identical: 1\n")
set(creation_damaged_report "^FAIL  a.png: 1 creations, 1 failed. first failure: png: a chunk's checksum is wrong\n\nfiles: 1, PNGs: 1\n.*\ncreations: 0, byte-identical after decode and re-encode: 0\n128x128 RGBA PNGs that failed to decode or to come back identical: 1\n")
set(creation_differ_report "^FAIL  a.png: 1 creations, 1 failed. first failure: the rewritten PNG differs\n\nfiles: 1, PNGs: 1\n.*\ncreations: 1, byte-identical after decode and re-encode: 0\n128x128 RGBA PNGs that failed to decode or to come back identical: 1\n")
foreach(case bad damaged differ)
  add_test(NAME creation_roundtrip_${case} COMMAND spode-creation-roundtrip ${sample_packages}/creations-${case})
  set_tests_properties(creation_roundtrip_${case} PROPERTIES FIXTURES_REQUIRED sample_packages WILL_FAIL TRUE)
  add_test(NAME creation_roundtrip_${case}_report COMMAND spode-creation-roundtrip ${sample_packages}/creations-${case})
  set_tests_properties(creation_roundtrip_${case}_report PROPERTIES FIXTURES_REQUIRED sample_packages
    PASS_REGULAR_EXPRESSION "${creation_${case}_report}.*RESULT: fail\n$")
endforeach()
add_test(NAME creation_roundtrip_none COMMAND spode-creation-roundtrip ${sample_packages}/good)
set_tests_properties(creation_roundtrip_none PROPERTIES FIXTURES_REQUIRED sample_packages PASS_REGULAR_EXPRESSION
  "creations: 0, byte-identical after decode and re-encode: 0\n.*no creations found\n$")
add_test(NAME creation_roundtrip_none_exit_code COMMAND spode-creation-roundtrip ${sample_packages}/good)
set_tests_properties(creation_roundtrip_none_exit_code PROPERTIES FIXTURES_REQUIRED sample_packages WILL_FAIL TRUE)

# Draws a triangle off screen on a software adapter (Mesa's lavapipe on Linux)
# and compares it with a reference image.
add_executable(spode_triangle_test gpu/triangle_test.cpp)
target_link_libraries(spode_triangle_test PRIVATE spode_gpu spode_core spode_warnings)
add_test(NAME gpu_triangle COMMAND spode_triangle_test ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/gpu/triangle.png
                                   ${CMAKE_CURRENT_BINARY_DIR}/triangle-actual.png)

# Opens the spode window on a virtual display, on a software adapter, and
# presents three cleared frames. A WebGPU error ends spode before the last line.
find_program(XVFB_RUN xvfb-run)
if(XVFB_RUN)
  add_test(NAME app_window COMMAND ${XVFB_RUN} -a $<TARGET_FILE:spode> --software --frames 3)
  set_tests_properties(app_window PROPERTIES PASS_REGULAR_EXPRESSION "frames presented: 3\n$")
else()
  message(WARNING "xvfb-run not found: the window test is not registered")
endif()
