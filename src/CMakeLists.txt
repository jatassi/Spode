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
  spode/formats/zlib_stream.cpp
  spode/version.cpp)
target_include_directories(spode_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(spode_core PRIVATE SPODE_VERSION="${PROJECT_VERSION}")
target_link_libraries(spode_core PRIVATE spode_warnings ZLIB::ZLIB)
