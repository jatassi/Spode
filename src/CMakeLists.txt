add_library(spode_core STATIC
  spode/formats/creation_data.cpp
  spode/formats/creation_png.cpp
  spode/formats/dbpf.cpp
  spode/formats/material_links.cpp
  spode/formats/png.cpp
  spode/formats/prop.cpp
  spode/formats/refpack.cpp
  spode/formats/shader_fragments.cpp
  spode/formats/shader_package.cpp
  spode/formats/spui.cpp
  spode/formats/spui_dump.cpp
  spode/formats/spui_names.cpp
  spode/formats/zlib_stream.cpp
  spode/version.cpp)
target_sources(spode_core PRIVATE spode/formats/rw4.cpp spode/formats/rw4_objects.cpp)
target_sources(spode_core PRIVATE spode/assets/part_mesh.cpp)
target_sources(spode_core PRIVATE spode/formats/spore_model.cpp)
target_sources(spode_core PRIVATE spode/formats/adventure_model.cpp)
target_sources(spode_core PRIVATE spode/shaders/d3d9_bytecode.cpp spode/shaders/d3d9_to_wgsl.cpp)
target_sources(spode_core PRIVATE spode/formats/raster_pixels.cpp)
target_include_directories(spode_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_sources(spode_core PRIVATE spode/assets/packages.cpp spode/assets/part.cpp)
target_compile_definitions(spode_core PRIVATE SPODE_VERSION="${PROJECT_VERSION}")
target_link_libraries(spode_core PRIVATE spode_warnings ZLIB::ZLIB)

# WebGPU through Dawn: device setup and reading images back.
add_library(spode_gpu STATIC spode/gpu/gpu.cpp)
target_sources(spode_gpu PRIVATE spode/gpu/part_renderer.cpp)
target_include_directories(spode_gpu PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(spode_gpu PUBLIC dawn::webgpu_dawn spode_core PRIVATE spode_warnings)
