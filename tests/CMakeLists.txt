add_executable(spode_version_test version_test.cpp)
target_link_libraries(spode_version_test PRIVATE spode_core spode_warnings)
add_test(NAME version COMMAND spode_version_test "${PROJECT_VERSION}")

foreach(name creation_data creation_png dbpf material_links name_hash png prop refpack shader_fragments shader_package
        spore_model)
  add_executable(spode_${name}_test formats/${name}_test.cpp)
  target_link_libraries(spode_${name}_test PRIVATE spode_core spode_warnings)
  add_test(NAME ${name} COMMAND spode_${name}_test)
endforeach()

add_test(NAME app_runs COMMAND spode --version)
set_tests_properties(app_runs PROPERTIES PASS_REGULAR_EXPRESSION "^Spode ${PROJECT_VERSION}\n$")

# Apart from the list above, which every new format changes, so that pull requests in flight do not collide on it.
add_executable(spode_adventure_model_test formats/adventure_model_test.cpp)
target_link_libraries(spode_adventure_model_test PRIVATE spode_core spode_warnings)
add_test(NAME adventure_model COMMAND spode_adventure_model_test)
add_executable(spode_part_mesh_test assets/part_mesh_test.cpp)
target_link_libraries(spode_part_mesh_test PRIVATE spode_core spode_warnings)
add_test(NAME part_mesh COMMAND spode_part_mesh_test)
add_executable(spode_spui_test formats/spui_test.cpp)
target_link_libraries(spode_spui_test PRIVATE spode_core spode_warnings)
add_test(NAME spui COMMAND spode_spui_test)
add_executable(spode_spui_dump_test formats/spui_dump_test.cpp)
target_link_libraries(spode_spui_dump_test PRIVATE spode_core spode_warnings)
add_test(NAME spui_dump COMMAND spode_spui_dump_test)
add_executable(spode_d3d9_bytecode_test shaders/d3d9_bytecode_test.cpp)
target_link_libraries(spode_d3d9_bytecode_test PRIVATE spode_core spode_warnings)
add_test(NAME d3d9_bytecode COMMAND spode_d3d9_bytecode_test)
add_executable(spode_d3d9_to_wgsl_test shaders/d3d9_to_wgsl_test.cpp)
target_link_libraries(spode_d3d9_to_wgsl_test PRIVATE spode_core spode_warnings)
add_test(NAME d3d9_to_wgsl COMMAND spode_d3d9_to_wgsl_test)
add_executable(spode_raster_pixels_test formats/raster_pixels_test.cpp)
target_link_libraries(spode_raster_pixels_test PRIVATE spode_core spode_warnings)
add_test(NAME raster_pixels COMMAND spode_raster_pixels_test)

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

# Parts looked up by name in packages the test writes into the build tree.
add_executable(spode_part_test assets/part_test.cpp)
target_link_libraries(spode_part_test PRIVATE spode_core spode_warnings)
add_test(NAME part COMMAND spode_part_test ${CMAKE_CURRENT_BINARY_DIR}/part-test)
set_tests_properties(part PROPERTIES FIXTURES_SETUP part_samples)

# The view-part command, on the made-up install that the test above leaves behind.
set(view_install ${CMAKE_CURRENT_BINARY_DIR}/part-test/view)
add_test(NAME view_part_image COMMAND spode view-part ${view_install} square --image ${CMAKE_CURRENT_BINARY_DIR}/view-part-square.png)
set_tests_properties(view_part_image PROPERTIES FIXTURES_REQUIRED part_samples FIXTURES_SETUP view_part_image PASS_REGULAR_EXPRESSION
  "part: square, described in parts.package\nmesh: 4 vertices, 2 triangles\ntexture: 2 by 2 pixels\nadapter: [^\n]*, software\nwrote [^\n]*view-part-square.png\n$")
add_test(NAME view_part_image_exit_code COMMAND spode view-part ${view_install} bare --image ${CMAKE_CURRENT_BINARY_DIR}/view-part-bare.png --yaw 10 --pitch -20)
set_tests_properties(view_part_image_exit_code PROPERTIES FIXTURES_REQUIRED part_samples)
# The picture written shows the square: its texture's four colors, around the middle.
add_executable(spode_view_part_image_test apps/view_part_image_test.cpp)
target_link_libraries(spode_view_part_image_test PRIVATE spode_core spode_warnings)
add_test(NAME view_part_image_shows_part COMMAND spode_view_part_image_test ${CMAKE_CURRENT_BINARY_DIR}/view-part-square.png)
set_tests_properties(view_part_image_shows_part PROPERTIES FIXTURES_REQUIRED view_part_image)
# Each of these must fail and say why.
set(view_missing ${view_install} nothing --image ${CMAKE_CURRENT_BINARY_DIR}/view-part-none.png)
set(view_missing_report "^error: no part is named nothing ")
set(view_other_type ${view_install} other_type)
set(view_other_type_report "error: the part's model .group 0x00000077, instance 0x000000aa. is not an RW4 file but of type 0x00e6bce5, which is not read yet\n$")
set(view_no_install ${CMAKE_CURRENT_BINARY_DIR}/part-test/no-such-folder square)
set(view_no_install_report "^error: [^\n]*no-such-folder is not a folder\n$")
set(view_no_name ${view_install})
set(view_no_name_report "^usage: spode ")
set(view_bad_angle ${view_install} square --yaw north)
set(view_bad_angle_report "^usage: spode ")
set(view_version ${view_install} square --version)
set(view_version_report "^usage: spode ")
foreach(case missing other_type no_install no_name bad_angle version)
  add_test(NAME view_part_${case} COMMAND spode view-part ${view_${case}})
  set_tests_properties(view_part_${case} PROPERTIES FIXTURES_REQUIRED part_samples WILL_FAIL TRUE)
  add_test(NAME view_part_${case}_report COMMAND spode view-part ${view_${case}})
  set_tests_properties(view_part_${case}_report PROPERTIES FIXTURES_REQUIRED part_samples
    PASS_REGULAR_EXPRESSION "${view_${case}_report}")
endforeach()

add_executable(spode_compare_buffer_test formats/compare_buffer_test.cpp)
target_include_directories(spode_compare_buffer_test PRIVATE ${PROJECT_SOURCE_DIR}/apps/dbpf-roundtrip)
target_link_libraries(spode_compare_buffer_test PRIVATE spode_warnings)
add_test(NAME compare_buffer COMMAND spode_compare_buffer_test)

add_subdirectory(formats/rw4)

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
  "^ok    a.package: 2 creations\nok    foreign.png: 0 creations\nok    loose.PNG: 1 creations\n\nfiles: 3, PNGs: 7\nnot creations: 2 not 128x128 RGBA PNGs, 1 with chunks the game does not write, 1 with no creation data\ncreations: 3, byte-identical after decode and re-encode: 3\n128x128 RGBA PNGs that failed to decode or to come back identical: 0\ndata hidden in the pixels: 2, in a chunk: 1, cut off .image only.: 0\nheader version 5: 2\nheader version 6: 1\ntype 0x00001234: 2\ntype 0x366a930d: 1\nXML models: 2, with 2 blocks, 4 paints and 6 handles\nadventure models: 1, with 1 properties and 2 package resources\nRESULT: pass\n$")
add_test(NAME creation_roundtrip_good_exit_code COMMAND spode-creation-roundtrip ${sample_packages}/creations-good/loose.PNG)
set_tests_properties(creation_roundtrip_good_exit_code PROPERTIES FIXTURES_REQUIRED sample_packages)
# Three ways to fail: a header the reader refuses, a PNG that cannot be read, and a creation that decodes
# but is not written back with the same bytes.
set(creation_bad_report "^FAIL  a.package: 2 creations, 1 failed. first failure: instance 0xc0, creation data: only versions 5 and 6 are supported\n\nfiles: 1, PNGs: 5\n.*\ncreations: 2, byte-identical after decode and re-encode: 1\n128x128 RGBA PNGs that failed to decode or to come back identical: 1\n")
set(creation_damaged_report "^FAIL  a.png: 1 creations, 1 failed. first failure: png: a chunk's checksum is wrong\n\nfiles: 1, PNGs: 1\n.*\ncreations: 0, byte-identical after decode and re-encode: 0\n128x128 RGBA PNGs that failed to decode or to come back identical: 1\n")
set(creation_differ_report "^FAIL  a.png: 1 creations, 1 failed. first failure: the rewritten PNG differs\n\nfiles: 1, PNGs: 1\n.*\ncreations: 1, byte-identical after decode and re-encode: 0\n128x128 RGBA PNGs that failed to decode or to come back identical: 1\n")
# A fourth: a header the reader accepts, then a model that is not the XML the game writes.
set(creation_bad-model_report "^FAIL  a.package: 2 creations, 1 failed. first failure: instance 0xc0, spore model: at byte 0, the text does not continue with \"<.xml version=\"1.0\" encoding=\"UTF-8\".><sporemodel>\"\n\nfiles: 1, PNGs: 5\n.*\ncreations: 2, byte-identical after decode and re-encode: 1\n128x128 RGBA PNGs that failed to decode or to come back identical: 1\n")
foreach(case bad bad-model damaged differ)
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

# Runs shaders translated from Direct3D 9 bytecode on the software adapter and
# compares what they draw with values worked out by hand.
add_executable(spode_wgsl_render_test shaders/wgsl_render_test.cpp)
target_link_libraries(spode_wgsl_render_test PRIVATE spode_gpu spode_core spode_warnings)
add_test(NAME wgsl_render COMMAND spode_wgsl_render_test)
add_executable(spode_pipeline_errors_test gpu/pipeline_errors_test.cpp)
target_link_libraries(spode_pipeline_errors_test PRIVATE spode_gpu spode_warnings)
add_test(NAME gpu_pipeline_errors COMMAND spode_pipeline_errors_test)

# spode-shader-translate, on hand-assembled shaders that a helper writes into the build tree and on
# the sample shader package, whose made-up bytecode is not a shader. Dawn may print warnings first.
add_executable(spode_make_sample_shaders shaders/make_sample_shaders.cpp)
target_link_libraries(spode_make_sample_shaders PRIVATE spode_core spode_warnings)
set(sample_shaders ${CMAKE_CURRENT_BINARY_DIR}/sample-shaders)
add_test(NAME shader_translate_samples COMMAND spode_make_sample_shaders ${sample_shaders})
set_tests_properties(shader_translate_samples PROPERTIES FIXTURES_SETUP sample_shaders)
set(translated ${CMAKE_CURRENT_BINARY_DIR}/sample-shaders-wgsl)
add_test(NAME shader_translate_clean COMMAND ${CMAKE_COMMAND} -E rm -rf ${translated})
set_tests_properties(shader_translate_clean PROPERTIES FIXTURES_SETUP sample_shaders)
add_test(NAME shader_translate_good COMMAND spode-shader-translate --compile --write ${translated} ${sample_shaders}/good)
set_tests_properties(shader_translate_good PROPERTIES FIXTURES_REQUIRED sample_shaders FIXTURES_SETUP translated_shaders
  PASS_REGULAR_EXPRESSION
  "shaders: 3, distinct: 2\nps_3_0: 1\nvs_3_0: 1\ntranslated to WGSL: 2\ncompiled by Dawn: 2\nwritten: 2 files\nRESULT: pass\n$")
# A second run finds the files of the first and overwrites nothing.
add_test(NAME shader_translate_no_overwrite COMMAND spode-shader-translate --write ${translated} ${sample_shaders}/good/a.vso)
set_tests_properties(shader_translate_no_overwrite PROPERTIES FIXTURES_REQUIRED translated_shaders PASS_REGULAR_EXPRESSION
  "^shaders: 1, distinct: 1\nvs_3_0: 1\ntranslated to WGSL: 1\nwritten: 0 files\nfailed, 1 shaders: the output folder already holds [0-9a-f]+\\.vs\\.wgsl\nRESULT: fail\n$")
add_test(NAME shader_translate_bad COMMAND spode-shader-translate ${sample_shaders}/bad)
set_tests_properties(shader_translate_bad PROPERTIES FIXTURES_REQUIRED sample_shaders PASS_REGULAR_EXPRESSION
  "^shaders: 3, distinct: 3\nps_3_0: 1\nvs_3_0: 1\ntranslated to WGSL: 1\nfailed, 1 shaders: d3d9 shader: the first token is not a shader version\nfailed, 1 shaders: d3d9 to wgsl: dsx or dsy is not supported\nRESULT: fail\n$")
add_test(NAME shader_translate_package COMMAND spode-shader-translate ${sample_packages}/smt-good)
set_tests_properties(shader_translate_package PROPERTIES FIXTURES_REQUIRED sample_packages PASS_REGULAR_EXPRESSION
  "^shaders: 4, distinct: 3\ntranslated to WGSL: 0\nfailed, 1 shaders: d3d9 shader: .*RESULT: fail\n$")
foreach(case bad package)
  add_test(NAME shader_translate_${case}_exit_code COMMAND spode-shader-translate
           $<IF:$<STREQUAL:${case},bad>,${sample_shaders}/bad,${sample_packages}/smt-good>)
  set_tests_properties(shader_translate_${case}_exit_code PROPERTIES FIXTURES_REQUIRED "sample_shaders;sample_packages" WILL_FAIL TRUE)
endforeach()
add_test(NAME shader_translate_usage COMMAND spode-shader-translate --compile)
set_tests_properties(shader_translate_usage PROPERTIES PASS_REGULAR_EXPRESSION "^usage: spode-shader-translate ")

# Draws a made-up box with the part renderer, the same way.
add_executable(spode_part_renderer_test gpu/part_renderer_test.cpp)
target_link_libraries(spode_part_renderer_test PRIVATE spode_gpu spode_core spode_warnings)
add_test(NAME gpu_part_renderer COMMAND spode_part_renderer_test ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/gpu/part-box.png
                                        ${CMAKE_CURRENT_BINARY_DIR}/part-box-actual.png)

# The .smt round-trip tool, on packages from the same helper. It extracts the sample's made-up
# bytecode into the build tree, and each extracted file is compared with what the helper saved.
set(smt_extracted ${CMAKE_CURRENT_BINARY_DIR}/smt-extracted)
add_test(NAME smt_roundtrip_good COMMAND spode-smt-roundtrip --extract ${smt_extracted} ${sample_packages}/smt-good)
set_tests_properties(smt_roundtrip_good PROPERTIES FIXTURES_REQUIRED sample_packages FIXTURES_SETUP smt_extracted
  PASS_REGULAR_EXPRESSION
  "^ok    sub/a.package: 3 .smt files\n\npackages: 1, .smt files: 3, byte-identical after rewrite: 3\nshader packages: 1, holding 1 standard shaders with 2 entries, 1 shader builders with 1 entries, 1 assembled vertex shaders and 2 assembled pixel shaders\nshader fragments files: 1, holding 2 vertex fragments and 1 pixel fragments in use\nmaterial links files: 1, holding 2 materials that name 2 textures\nbytecode: 4 shaders, 62 bytes, 3 distinct\nextracted: 4 files\nRESULT: pass\n$")
set(smt_folder ${smt_extracted}/sub_a.package/00000003)
foreach(pair standard-0-abcdef01-2.vso=vertex.vso standard-0-abcdef01-2.pso=pixel.pso vertex-0.vso=vertex.vso pixel-1.pso=pixel-1.pso)
  string(REPLACE "=" ";" pair ${pair})
  list(GET pair 0 extracted)
  list(GET pair 1 expected)
  add_test(NAME smt_extracted_${extracted}
           COMMAND ${CMAKE_COMMAND} -E compare_files ${smt_folder}/${extracted} ${sample_packages}/smt-expected/${expected})
  set_tests_properties(smt_extracted_${extracted} PROPERTIES FIXTURES_REQUIRED "sample_packages;smt_extracted")
endforeach()
# Without --extract the tool reports the same counts and writes nothing.
add_test(NAME smt_roundtrip_no_extract COMMAND spode-smt-roundtrip ${sample_packages}/smt-good/sub/a.package)
set_tests_properties(smt_roundtrip_no_extract PROPERTIES FIXTURES_REQUIRED sample_packages PASS_REGULAR_EXPRESSION
  "^ok    a.package: 3 .smt files\n.*\nbytecode: 4 shaders, 62 bytes, 3 distinct\nRESULT: pass\n$")
set(smt_cut_report "group 0x40212004, instance 0x3, shader package: the file ends early")
set(smt_long_report "group 0x40212004, instance 0x3, shader package: there are bytes after the end")
set(smt_group_report "group 0x40212009, instance 0x3, an .smt file in a group this tool does not know")
foreach(case cut long group)
  add_test(NAME smt_roundtrip_${case} COMMAND spode-smt-roundtrip ${sample_packages}/smt-${case})
  set_tests_properties(smt_roundtrip_${case} PROPERTIES FIXTURES_REQUIRED sample_packages WILL_FAIL TRUE)
  add_test(NAME smt_roundtrip_${case}_report COMMAND spode-smt-roundtrip ${sample_packages}/smt-${case})
  set_tests_properties(smt_roundtrip_${case}_report PROPERTIES FIXTURES_REQUIRED sample_packages PASS_REGULAR_EXPRESSION
    # The "." after "failed" stands for a semicolon, which would split the expression into a list.
    "^FAIL  a.package: 3 .smt files, 1 failed. first failure: ${smt_${case}_report}\n\npackages: 1, .smt files: 3, byte-identical after rewrite: 2\n.*RESULT: fail\n$")
endforeach()
# Extraction that cannot be done in full fails the run: a second package whose files would land on the
# first one's (each test has an output folder of its own, emptied first), and an output folder that cannot be
# made. Neither report may show where the output folder is.
set(smt_twice ${CMAKE_CURRENT_BINARY_DIR}/smt-extracted-twice)
add_test(NAME smt_extract_clean COMMAND ${CMAKE_COMMAND} -E rm -rf ${smt_extracted} ${smt_twice} ${smt_twice}-report)
set_tests_properties(smt_extract_clean PROPERTIES FIXTURES_SETUP smt_clean)
set_tests_properties(smt_roundtrip_good PROPERTIES FIXTURES_REQUIRED "sample_packages;smt_clean")
set(smt_collide_args ${sample_packages}/smt-good ${sample_packages}/smt-good-twin)
set(smt_collide_report "^ok    sub/a.package: 3 .smt files\nFAIL  sub_a.package: 3 .smt files, 1 failed. first failure: group 0x40212004, instance 0x3, the output folder already holds standard-0-abcdef01-2.vso\n\n.*\nextracted: 4 files\nRESULT: fail\n$")
set(smt_blocked_args ${sample_packages}/smt-good)
set(smt_collide_folder ${smt_twice})
set(smt_blocked_folder ${sample_packages}/smt-not-a-folder/out)
set(smt_blocked_report "^FAIL  sub/a.package: 3 .smt files, 1 failed. first failure: group 0x40212004, instance 0x3, the output folder: [A-Za-z ]+\n\n.*\nextracted: 0 files\nRESULT: fail\n$")
foreach(case collide blocked)
  add_test(NAME smt_extract_${case} COMMAND spode-smt-roundtrip --extract ${smt_${case}_folder} ${smt_${case}_args})
  set_tests_properties(smt_extract_${case} PROPERTIES FIXTURES_REQUIRED "sample_packages;smt_clean" WILL_FAIL TRUE)
  add_test(NAME smt_extract_${case}_report COMMAND spode-smt-roundtrip --extract ${smt_${case}_folder}-report ${smt_${case}_args})
  set_tests_properties(smt_extract_${case}_report PROPERTIES FIXTURES_REQUIRED "sample_packages;smt_clean"
    PASS_REGULAR_EXPRESSION "${smt_${case}_report}")
endforeach()
add_test(NAME smt_roundtrip_garbage_exit_code COMMAND spode-smt-roundtrip ${sample_packages}/garbage)
set_tests_properties(smt_roundtrip_garbage_exit_code PROPERTIES FIXTURES_REQUIRED sample_packages WILL_FAIL TRUE)
add_test(NAME smt_roundtrip_none COMMAND spode-smt-roundtrip ${sample_packages}/good)
set_tests_properties(smt_roundtrip_none PROPERTIES FIXTURES_REQUIRED sample_packages PASS_REGULAR_EXPRESSION
  "^\npackages: 3, .smt files: 0, .*no .smt files found\n$")
add_test(NAME smt_roundtrip_none_exit_code COMMAND spode-smt-roundtrip ${sample_packages}/good)
set_tests_properties(smt_roundtrip_none_exit_code PROPERTIES FIXTURES_REQUIRED sample_packages WILL_FAIL TRUE)
add_test(NAME smt_roundtrip_garbage_report COMMAND spode-smt-roundtrip ${sample_packages}/garbage)
set_tests_properties(smt_roundtrip_garbage_report PROPERTIES FIXTURES_REQUIRED sample_packages PASS_REGULAR_EXPRESSION
  "^FAIL  a.package: 0 .smt files. dbpf: the file is too short for a header\n.*RESULT: fail\n$")

# Opens the spode window on a virtual display, on a software adapter, and
# presents three cleared frames. A WebGPU error ends spode before the last line.
find_program(XVFB_RUN xvfb-run)
if(XVFB_RUN)
  add_test(NAME app_window COMMAND ${XVFB_RUN} -a $<TARGET_FILE:spode> --software --frames 3)
  set_tests_properties(app_window PROPERTIES PASS_REGULAR_EXPRESSION "frames presented: 3\n$")
  add_test(NAME view_part_window COMMAND ${XVFB_RUN} -a $<TARGET_FILE:spode> view-part ${view_install} square --software --frames 3)
  set_tests_properties(view_part_window PROPERTIES FIXTURES_REQUIRED part_samples PASS_REGULAR_EXPRESSION
    "part: square, described in parts.package\nmesh: 4 vertices, 2 triangles\ntexture: 2 by 2 pixels\nadapter: [^\n]*\nframes presented: 3\n$")
else()
  message(WARNING "xvfb-run not found: the window test is not registered")
endif()

# The spode-spui tool, run on packages that a helper of its own writes into the build tree.
add_executable(spode_make_sample_layouts formats/make_sample_layouts.cpp)
target_link_libraries(spode_make_sample_layouts PRIVATE spode_core spode_warnings)
set(sample_layouts ${CMAKE_CURRENT_BINARY_DIR}/sample-layouts)
add_test(NAME spui_tool_samples COMMAND spode_make_sample_layouts ${sample_layouts})
set_tests_properties(spui_tool_samples PROPERTIES FIXTURES_SETUP sample_layouts)
# name, pass or fail, expected output, arguments. A "." stands for each semicolon in the reports:
# a semicolon would split the expression into a list.
function(spui_tool_test name outcome expected)
  add_test(NAME spui_tool_${name}_report COMMAND spode-spui ${ARGN})
  set_tests_properties(spui_tool_${name}_report PROPERTIES FIXTURES_REQUIRED sample_layouts
    PASS_REGULAR_EXPRESSION "${expected}")
  add_test(NAME spui_tool_${name}_exit_code COMMAND spode-spui ${ARGN})
  set_tests_properties(spui_tool_${name}_exit_code PROPERTIES FIXTURES_REQUIRED sample_layouts)
  if(outcome STREQUAL "fail")
    set_tests_properties(spui_tool_${name}_exit_code PROPERTIES WILL_FAIL TRUE)
  endif()
endfunction()
spui_tool_test(roundtrip_good pass
  "^ok    a.package: 2 SPUI files\nok    nested/B.PACKAGE: 1 SPUI files\n\npackages: 2, SPUI files: 3, byte-identical after rewrite: 3\nimages: 0, atlases: 2, hit masks: 0\nobjects: 44, roots: 3, properties: 52\ntype 9: 40 properties\ntype 11: 2 properties\ntype 16: 2 properties\ntype 18: 2 properties\ntype 19: 4 properties\ntype 20: 2 properties\nstructure field 0x0000007a: 2 properties\nRESULT: pass\n$"
  roundtrip ${sample_layouts}/good)
spui_tool_test(roundtrip_one_package pass "^ok    a.package: 2 SPUI files\n\npackages: 1, SPUI files: 2, .*RESULT: pass\n$"
  roundtrip ${sample_layouts}/good/a.package)
spui_tool_test(roundtrip_bad fail
  "^FAIL  a.package: 2 SPUI files, 1 failed. first failure: instance 0x000000b0, spui: the file ends early\n\npackages: 1, SPUI files: 2, byte-identical after rewrite: 1\nimages: 0, atlases: 1, .*RESULT: fail\n$"
  roundtrip ${sample_layouts}/bad)
spui_tool_test(roundtrip_none fail "^ok    a.package: 0 SPUI files\n.*\nno SPUI files found\n$"
  roundtrip ${sample_layouts}/none)
# A package that cannot be read is a failure, not an absence of SPUI files.
spui_tool_test(roundtrip_garbage fail
  "^FAIL  a.package: 0 SPUI files. dbpf: the file is too short for a header\n.*RESULT: fail\n$"
  roundtrip ${sample_layouts}/garbage)
spui_tool_test(dump_by_id pass
  "^layout 0x000000b0 in group 0x40464200\nimages: 0, atlases: 1, hit masks: 0, objects: 2\natlas 0: instance 0x00000001, type 0x00000002, group 0x00000003\nroot object 1: class 0x000000c0\n  0x00000030 text = \"Root\"\n  0x00000033 reference =\n    object 0: class 0x000000c1\n      0x00000031 rect = .0, 0, 80, 60.\n      0x00000032 struct = .unknown field 0x0000007a.\n        struct 0:\n          0x00000001 float = 0.5\n      0x00000033 reference =\n        atlas 0\n$"
  dump ${sample_layouts}/good/a.package 0xB0)
spui_tool_test(dump_by_name pass
  "^layout 0x[0-9a-f]+ in group 0x40464200\nimages: 0, atlases: 0, hit masks: 0, objects: 40\nroot object 0: class 0x00000000\n  0x00000034 uint32.4. = 0x00000007, 0x00000007, 0x00000007, 0x00000007\napart from the roots' trees: object 1: "
  dump ${sample_layouts}/good/a.package samplelayout)
spui_tool_test(dump_missing fail "^error: the package has no SPUI file with instance 0x000000b7\n$"
  dump ${sample_layouts}/good/a.package 0xb7)
spui_tool_test(dump_damaged fail "^error: spui: the file ends early\n$" dump ${sample_layouts}/bad/a.package 0xB0)
spui_tool_test(dump_garbage fail "^error: dbpf: the file is too short for a header\n$"
  dump ${sample_layouts}/garbage/a.package 0xB0)
spui_tool_test(usage fail "^usage: spode-spui roundtrip " dump ${sample_layouts}/good/a.package)
