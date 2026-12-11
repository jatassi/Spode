#include "spode/formats/rw4_objects.hpp"

#include <cstdint>
#include <initializer_list>
#include <stdexcept>
#include <vector>

#include "../check.hpp"
#include "spode/formats/format_error.hpp"

using namespace spode::formats;
using Bytes = std::vector<std::uint8_t>;

namespace {

// A section assembled from 32-bit little-endian words.
Bytes words(std::initializer_list<std::uint32_t> values) {
  Bytes out;
  for (const std::uint32_t value : values) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
  }
  return out;
}

Bytes without_last(Bytes bytes, std::size_t count = 1) {
  bytes.resize(bytes.size() - count);
  return bytes;
}

Bytes with_extra(Bytes bytes, std::size_t count = 1) {
  bytes.resize(bytes.size() + count);
  return bytes;
}

void test_references() {
  Rw4File file;
  file.types = {kRw4Raster};
  file.sections = {{kRw4BaseResource, 4, {}}, {kRw4Raster, 4, {}}};
  file.sub_references = {{1, 8}, {7, 0}};
  CHECK(rw4_referenced_section(file, 0) == std::size_t{0});
  CHECK(rw4_referenced_section(file, 1) == std::size_t{1});
  CHECK(!rw4_referenced_section(file, kRw4NoReference).has_value());
  CHECK(rw4_referenced_section(file, 0x00800000) == std::size_t{1});  // through a sub-reference
  CHECK_THROWS(rw4_referenced_section(file, 2), FormatError);           // no such section
  CHECK_THROWS(rw4_referenced_section(file, 0x00800001), FormatError);  // a sub-reference to no section
  CHECK_THROWS(rw4_referenced_section(file, 0x00800002), FormatError);  // no such sub-reference
  CHECK_THROWS(rw4_referenced_section(file, 0x00400001), FormatError);  // "none" with stray bits
  CHECK_THROWS(rw4_referenced_section(file, 0x00C00000), FormatError);  // an unknown kind
}

void test_raster() {
  // "DXT5", flags and depth, a leftover address, 256 x 128, 8, 9 levels, zeros, the data.
  const Bytes section = words({0x35545844, 0x00021008, 0x025C0ABC, 0x00800100, 0x00000908, 0, 0, 3});
  const Rw4Raster raster = read_rw4_raster(section);
  CHECK(raster.format == 0x35545844 && raster.flags == 0x1008 && raster.volume_depth == 2);
  CHECK((raster.flags & kRw4RasterCube) != 0);
  CHECK(raster.runtime_texture == 0x025C0ABC && raster.width == 256 && raster.height == 128);
  CHECK(raster.unknown_10 == 8 && raster.mipmap_levels == 9 && raster.data == 3);
  CHECK(write_rw4_raster(raster) == section);
  CHECK(write_rw4_raster(Rw4Raster{}).size() == 32);
  CHECK_THROWS(read_rw4_raster(without_last(section)), FormatError);
  CHECK_THROWS(read_rw4_raster(with_extra(section)), FormatError);
}

void test_vertex_description() {
  // Two elements: a position of three floats, and a packed normal 12 bytes in.
  const Bytes section = words({0, 0, 0x11223344, 0x10AA0002, 0x00080045, 0x01010101,  //
                               0x00000000, 0x00000002, 0,                           //
                               0x000C0000, 0x00030005, 2});
  const Rw4VertexDescription description = read_rw4_vertex_description(section);
  CHECK(description.runtime_declaration == 0x11223344 && description.unknown_0e == 0xAA);
  CHECK(description.vertex_size == 16 && description.element_flags == 0x00080045);
  CHECK(description.unknown_14 == 0x01010101 && description.elements.size() == 2);
  if (description.elements.size() == 2) {
    const Rw4VertexElement& normal = description.elements[1];
    CHECK(normal.stream == 0 && normal.offset == 12 && normal.type == 5 && normal.method == 0);
    CHECK(normal.usage == 3 && normal.usage_index == 0 && normal.rw_usage == 2);
    CHECK(description.elements[0].type == 2 && description.elements[0].offset == 0);
  }
  CHECK(write_rw4_vertex_description(description) == section);
  CHECK_THROWS(read_rw4_vertex_description(without_last(section, 12)), FormatError);  // one element short
  CHECK_THROWS(read_rw4_vertex_description(with_extra(section, 12)), FormatError);
  CHECK_THROWS(read_rw4_vertex_description(without_last(section, 30)), FormatError);  // ends in the fields
  Rw4VertexDescription huge;
  huge.elements.resize(0x10000);  // the count is a 16-bit field
  CHECK_THROWS(write_rw4_vertex_description(huge), std::invalid_argument);
}

void test_buffers() {
  const Bytes vertices = words({5, 0x02000000, 0, 524, 8, 36, 2});
  const Rw4VertexBuffer vertex_buffer = read_rw4_vertex_buffer(vertices);
  CHECK(vertex_buffer.description == 5 && vertex_buffer.runtime_buffer == 0x02000000 && vertex_buffer.base_vertex == 0);
  CHECK(vertex_buffer.vertex_count == 524 && vertex_buffer.unknown_10 == 8 && vertex_buffer.vertex_size == 36);
  CHECK(vertex_buffer.data == 2);
  CHECK(write_rw4_vertex_buffer(vertex_buffer) == vertices);
  CHECK_THROWS(read_rw4_vertex_buffer(without_last(vertices)), FormatError);
  CHECK_THROWS(read_rw4_vertex_buffer(with_extra(vertices)), FormatError);

  const Bytes indices = words({0x02000010, 1, 2622, 8, 101, 4, 0});
  const Rw4IndexBuffer index_buffer = read_rw4_index_buffer(indices);
  CHECK(index_buffer.runtime_buffer == 0x02000010 && index_buffer.start_index == 1 && index_buffer.index_count == 2622);
  CHECK(index_buffer.usage == 8 && index_buffer.format == 101 && index_buffer.primitive_type == 4);
  CHECK(index_buffer.data == 0);
  CHECK(write_rw4_index_buffer(index_buffer) == indices);
  CHECK_THROWS(read_rw4_index_buffer(without_last(indices)), FormatError);
  CHECK_THROWS(read_rw4_index_buffer(with_extra(indices)), FormatError);
}

void test_mesh() {
  const Bytes section = words({40, 4, 16, 874, 2, 6, 2622, 3, 524, 8, kRw4NoReference});
  const Rw4Mesh mesh = read_rw4_mesh(section);
  CHECK(mesh.unknown_00 == 40 && mesh.primitive_type == 4 && mesh.index_buffer == 16);
  CHECK(mesh.triangle_count == 874 && mesh.first_index == 6 && mesh.index_count == 2622);
  CHECK(mesh.first_vertex == 3 && mesh.vertex_count == 524);
  CHECK(mesh.vertex_buffers == (std::vector<std::uint32_t>{8, kRw4NoReference}));
  CHECK(write_rw4_mesh(mesh) == section);
  CHECK_THROWS(read_rw4_mesh(without_last(section, 4)), FormatError);  // one buffer short
  CHECK_THROWS(read_rw4_mesh(with_extra(section, 4)), FormatError);
  CHECK_THROWS(read_rw4_mesh(without_last(section, 2)), FormatError);

  const Bytes link_section = words({9, 2, 10, 11});
  const Rw4MeshStateLink link = read_rw4_mesh_state_link(link_section);
  CHECK(link.mesh == 9 && link.states == (std::vector<std::uint32_t>{10, 11}));
  CHECK(write_rw4_mesh_state_link(link) == link_section);
  CHECK_THROWS(read_rw4_mesh_state_link(without_last(link_section, 4)), FormatError);
  CHECK_THROWS(read_rw4_mesh_state_link(words({9})), FormatError);
}

void test_skeleton() {
  // At offset 0x200: the offsets of the flags, parents and names, the count,
  // the ID, the count again, then two names, two flags and two parents.
  const Bytes section = words({0x220, 0x228, 0x218, 2, 0xABCD, 2, 0x1111, 0x2222, 7, 9, 0xFFFFFFFF, 0});
  const Rw4Skeleton skeleton = read_rw4_skeleton(section, 0x200);
  CHECK(skeleton.id == 0xABCD && skeleton.bones.size() == 2);
  if (skeleton.bones.size() == 2) {
    CHECK(skeleton.bones[0] == (Rw4Bone{0x1111, 7, -1}));
    CHECK(skeleton.bones[1] == (Rw4Bone{0x2222, 9, 0}));
  }
  CHECK(write_rw4_skeleton(skeleton, 0x200) == section);
  CHECK(write_rw4_skeleton(skeleton, 0x300) != section);  // the offsets move with the section
  CHECK_THROWS(read_rw4_skeleton(section, 0x204), FormatError);
  CHECK_THROWS(read_rw4_skeleton(without_last(section, 4), 0x200), FormatError);
  CHECK_THROWS(read_rw4_skeleton(with_extra(section, 12), 0x200), FormatError);
  Bytes bad = section;
  bad[20] = 3;  // the second count
  CHECK_THROWS(read_rw4_skeleton(bad, 0x200), FormatError);
  bad = section;
  bad[0] = 0x24;  // the flags' offset
  CHECK_THROWS(read_rw4_skeleton(bad, 0x200), FormatError);
  CHECK_THROWS(write_rw4_skeleton(skeleton, 0xFFFFFFF0), std::invalid_argument);
  const Rw4Skeleton empty = read_rw4_skeleton(words({0x18, 0x18, 0x18, 0, 5, 0}), 0);
  CHECK(empty.id == 5 && empty.bones.empty());
}

void test_animations() {
  // The IDs are not sorted, and the order survives.
  const Bytes section = words({0x00800000, 2, 0x9000, 4, 0x1000, 5});
  const Rw4Animations animations = read_rw4_animations(section);
  CHECK(animations.self_reference == 0x00800000 && animations.entries.size() == 2);
  if (animations.entries.size() == 2) {
    CHECK(animations.entries[0] == (Rw4Animations::Entry{0x9000, 4}));
    CHECK(animations.entries[1] == (Rw4Animations::Entry{0x1000, 5}));
  }
  CHECK(write_rw4_animations(animations) == section);
  CHECK_THROWS(read_rw4_animations(without_last(section, 8)), FormatError);
  CHECK_THROWS(read_rw4_animations(with_extra(section, 4)), FormatError);
  CHECK(read_rw4_animations(words({kRw4NoReference, 0})).entries.empty());
}

}  // namespace

int main() {
  test_references();
  test_raster();
  test_vertex_description();
  test_buffers();
  test_mesh();
  test_skeleton();
  test_animations();
  return check_result();
}
