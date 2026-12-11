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
  "^ok    a.package: 2 RW4 files\nok    nested/B.PACKAGE: 2 RW4 files\n\npackages: 2, RW4 files: 4, byte-identical after rewrite: 4\nkind 0x00000001: 2 files\nkind 0x04000000: 2 files\nsection type 0x00010030: 8 sections, 280 bytes\nsection type 0x00020003: 4 sections, 128 bytes\nsection type 0x00020004: 2 sections, 96 bytes\nsection type 0x00020005: 2 sections, 56 bytes\nsection type 0x00020007: 2 sections, 56 bytes\nsection type 0x00020009: 2 sections, 80 bytes\nsection type 0x0002000b: 2 sections, 10 bytes\nsection type 0x0002001a: 2 sections, 24 bytes\nsection type 0x00070001: 2 sections, 96 bytes\nsection type 0x00070002: 2 sections, 96 bytes\nsection type 0x00ff0001: 2 sections, 48 bytes\nsub-references: 2\nsections with a reader of their own: 18, byte-identical after rewrite: 18\nreferences they hold, all to sections that exist: 24\nRESULT: pass\n$")
add_test(NAME rw4_roundtrip_good_exit_code COMMAND spode-rw4-roundtrip ${samples}/good/a.package)
set_tests_properties(rw4_roundtrip_good_exit_code PROPERTIES FIXTURES_REQUIRED rw4_samples)

# A "." stands for each semicolon in these reports: a semicolon would split the expression into a list.
set(report_bad "^FAIL  a.package: 2 RW4 files, 1 failed. first failure: instance 0x000000a0, rw4: the header or the layout differs from what the writer produces\n\npackages: 1, RW4 files: 2, byte-identical after rewrite: 1\nkind 0x04000000: 1 files\n")
# A package that cannot be read is a failure, not an absence of RW4 files.
set(report_garbage "^FAIL  a.package: 0 RW4 files. dbpf: the file is too short for a header\n")
# Files that read as a whole but hold a section its own reader refuses.
set(report_bad-sections "^FAIL  a.package: 1 RW4 files, 1 failed. first failure: instance 0x000000a0, rw4: a section's size does not fit its count\nFAIL  b.package: 1 RW4 files, 1 failed. first failure: instance 0x000000b0, rw4: a reference names nothing in the file\n\npackages: 2, RW4 files: 2, byte-identical after rewrite: 0\n")
foreach(case bad bad-sections garbage)
  add_test(NAME rw4_roundtrip_${case} COMMAND spode-rw4-roundtrip ${samples}/${case})
  set_tests_properties(rw4_roundtrip_${case} PROPERTIES FIXTURES_REQUIRED rw4_samples WILL_FAIL TRUE)
  add_test(NAME rw4_roundtrip_${case}_report COMMAND spode-rw4-roundtrip ${samples}/${case})
  set_tests_properties(rw4_roundtrip_${case}_report PROPERTIES FIXTURES_REQUIRED rw4_samples
    PASS_REGULAR_EXPRESSION "${report_${case}}.*RESULT: fail\n$")
endforeach()

add_test(NAME rw4_roundtrip_none COMMAND spode-rw4-roundtrip ${samples}/none)
set_tests_properties(rw4_roundtrip_none PROPERTIES FIXTURES_REQUIRED rw4_samples PASS_REGULAR_EXPRESSION
  "^ok    a.package: 0 RW4 files\n\npackages: 1, RW4 files: 0, byte-identical after rewrite: 0\nsub-references: 0\nsections with a reader of their own: 0, byte-identical after rewrite: 0\nreferences they hold, all to sections that exist: 0\nno RW4 files found\n$")
add_test(NAME rw4_roundtrip_none_exit_code COMMAND spode-rw4-roundtrip ${samples}/none)
set_tests_properties(rw4_roundtrip_none_exit_code PROPERTIES FIXTURES_REQUIRED rw4_samples WILL_FAIL TRUE)

# The listing tool, on loose files and packages from the same helper.
add_test(NAME rw4_info_model COMMAND spode-rw4-info ${samples}/loose/model.rw4)
set_tests_properties(rw4_info_model PROPERTIES FIXTURES_REQUIRED rw4_samples PASS_REGULAR_EXPRESSION
  "^kind: model, sections: 13, sub-references: 1\ntextures: 1\n  section 6: DXT5, 8 x 4, 1 mipmap levels, 32 bytes\nmeshes: 1\n  section 5: 2 triangles, 4 vertices, indices 0 to 6 of 6 .16-bit, 12 bytes.\n    vertex buffer: 4 vertices of 16 bytes .64 bytes.: position float3, normal ubyte4\nskeletons: 1\n  section 8: ID 0x00000051, 2 bones\nanimations: 2\n  ID 0x00009000: section 9\n  ID 0x00001000: none\n$")
add_test(NAME rw4_info_texture COMMAND spode-rw4-info ${samples}/loose/texture.rw4)
set_tests_properties(rw4_info_texture PROPERTIES FIXTURES_REQUIRED rw4_samples PASS_REGULAR_EXPRESSION
  "^kind: texture, sections: 2, sub-references: 0\ntextures: 1\n  section 1: DXT5, 8 x 4, 1 mipmap levels, 32 bytes\nmeshes: 0\nskeletons: 0\nanimations: 0\n$")
add_test(NAME rw4_info_package COMMAND spode-rw4-info ${samples}/good/a.package)
set_tests_properties(rw4_info_package PROPERTIES FIXTURES_REQUIRED rw4_samples PASS_REGULAR_EXPRESSION
  "^group 0x00000001 instance 0x000000a0: model, 1 meshes, 1 textures\ngroup 0x00000001 instance 0x000000c0: texture, 0 meshes, 1 textures\n2 RW4 files\n$")
add_test(NAME rw4_info_package_file COMMAND spode-rw4-info ${samples}/good/a.package 1 C0)
set_tests_properties(rw4_info_package_file PROPERTIES FIXTURES_REQUIRED rw4_samples PASS_REGULAR_EXPRESSION
  "^kind: texture, sections: 2, sub-references: 0\ntextures: 1\n")
# Each of these must fail and say why.
set(info_short_mesh ${samples}/loose/short-mesh.rw4)
set(info_short_mesh_report "error: rw4: a section's size does not fit its count\n$")
set(info_missing ${samples}/good/a.package 1 C1)
set(info_missing_report "^error: the package has no RW4 file with those IDs\n$")
set(info_bad_id ${samples}/good/a.package 1 zz)
set(info_bad_id_report "^error: not a 32-bit hexadecimal ID: zz\n$")
set(info_garbage ${samples}/garbage/a.package)
set(info_garbage_report "^error: dbpf: the file is too short for a header\n$")
set(info_usage ${samples}/good/a.package 1)
set(info_usage_report "^usage: spode-rw4-info <RW4 file>\n")
foreach(case short_mesh missing bad_id garbage usage)
  add_test(NAME rw4_info_${case} COMMAND spode-rw4-info ${info_${case}})
  set_tests_properties(rw4_info_${case} PROPERTIES FIXTURES_REQUIRED rw4_samples WILL_FAIL TRUE)
  add_test(NAME rw4_info_${case}_report COMMAND spode-rw4-info ${info_${case}})
  set_tests_properties(rw4_info_${case}_report PROPERTIES FIXTURES_REQUIRED rw4_samples
    PASS_REGULAR_EXPRESSION "${info_${case}_report}")
endforeach()
