#include "spode/assets/part_mesh.hpp"

#include <cstddef>
#include <cstring>
#include <map>
#include <span>

#include "spode/formats/format_error.hpp"
#include "spode/formats/rw4_objects.hpp"

namespace spode::assets {
namespace {

using formats::FormatError;
using formats::Rw4File;

// Direct3D 9's numbers for what a vertex element is (D3DDECLUSAGE) and how it
// is stored (D3DDECLTYPE), and for a list of triangles and the index sizes.
constexpr std::uint8_t kUsagePosition = 0, kUsageNormal = 3, kUsageTexcoord = 5;
constexpr std::uint8_t kTypeFloat2 = 1, kTypeFloat3 = 2, kTypeUbyte4 = 5;
constexpr std::uint32_t kTriangleList = 4, kIndex16 = 101, kIndex32 = 102;

// The data of the section a reference names, which must be of the given type.
std::span<const std::uint8_t> follow(const Rw4File& file, std::uint32_t reference, std::uint32_t type) {
  const auto index = formats::rw4_referenced_section(file, reference);
  if (!index || file.sections[*index].type != type) throw FormatError("part mesh: a reference names a section of the wrong type");
  return file.sections[*index].data;
}

float read_float(const std::uint8_t* bytes) {
  // The file's floats are little-endian, as are the machines Spode runs on.
  float value;
  std::memcpy(&value, bytes, sizeof value);
  return value;
}

// Where a vertex buffer's vertices are in a PartMesh.
struct Placed {
  std::size_t base = 0;
  std::size_t count = 0;
};

// Appends the vertices of the vertex buffer in section `section`.
Placed append_vertices(const Rw4File& file, std::size_t section, PartMesh& out) {
  const formats::Rw4VertexBuffer buffer = formats::read_rw4_vertex_buffer(file.sections[section].data);
  const formats::Rw4VertexDescription description =
      formats::read_rw4_vertex_description(follow(file, buffer.description, formats::kRw4VertexDescription));
  const std::span<const std::uint8_t> vertex_data = follow(file, buffer.data, formats::kRw4BaseResource);
  const std::size_t vertex_size = buffer.vertex_size;
  if (vertex_size == 0 || vertex_data.size() / vertex_size < buffer.vertex_count) {
    throw FormatError("part mesh: the vertex data is too short");
  }

  const formats::Rw4VertexElement* position = nullptr;
  const formats::Rw4VertexElement* normal = nullptr;
  const formats::Rw4VertexElement* uv = nullptr;
  for (const formats::Rw4VertexElement& element : description.elements) {
    if (element.stream != 0 || element.usage_index != 0) continue;
    const std::size_t size = element.type == kTypeFloat2 ? 8 : element.type == kTypeFloat3 ? 12 : 4;
    if (element.offset + size > vertex_size) throw FormatError("part mesh: a vertex element does not fit in the vertex");
    if (element.usage == kUsagePosition && element.type == kTypeFloat3) position = &element;
    if (element.usage == kUsageNormal && (element.type == kTypeFloat3 || element.type == kTypeUbyte4)) normal = &element;
    if (element.usage == kUsageTexcoord && element.type == kTypeFloat2) uv = &element;
  }
  if (position == nullptr) throw FormatError("part mesh: the vertices have no position of three floats");
  // The two flags say what every vertex has, so one buffer without clears them.
  const Placed placed{out.vertices.size(), buffer.vertex_count};
  out.has_normals = (placed.base == 0 || out.has_normals) && normal != nullptr;
  out.has_uvs = (placed.base == 0 || out.has_uvs) && uv != nullptr;
  if (placed.base + placed.count > 0xFFFFFFFFu) throw FormatError("part mesh: too many vertices");
  for (std::size_t i = 0; i < placed.count; ++i) {
    const std::uint8_t* vertex = &vertex_data[i * vertex_size];
    PartVertex& made = out.vertices.emplace_back();
    for (std::size_t axis = 0; axis < 3; ++axis) {
      made.position[axis] = read_float(vertex + position->offset + axis * 4);
      if (normal != nullptr && normal->type == kTypeFloat3) made.normal[axis] = read_float(vertex + normal->offset + axis * 4);
      if (normal != nullptr && normal->type == kTypeUbyte4) {
        made.normal[axis] = (static_cast<float>(vertex[normal->offset + axis]) - 127.5f) / 127.5f;
      }
    }
    if (uv != nullptr) made.uv = {read_float(vertex + uv->offset), read_float(vertex + uv->offset + 4)};
  }
  return placed;
}

// Appends a mesh's triangles. `placed` remembers the vertex buffers already
// appended, by section, since the meshes of a file often share one.
void append_mesh(const Rw4File& file, const formats::Rw4Mesh& mesh, PartMesh& out, std::map<std::size_t, Placed>& placed) {
  if (mesh.primitive_type != kTriangleList) throw FormatError("part mesh: the mesh is not a list of triangles");
  if (mesh.vertex_buffers.size() != 1) throw FormatError("part mesh: the mesh does not have exactly one vertex buffer");
  if (mesh.vertex_buffers[0] == formats::kRw4NoReference) {
    throw FormatError("part mesh: the mesh has no vertex buffer (its vertices come from blend shapes, which are not read yet)");
  }
  const auto section = formats::rw4_referenced_section(file, mesh.vertex_buffers[0]);
  if (!section || file.sections[*section].type != formats::kRw4VertexBuffer) {
    throw FormatError("part mesh: a reference names a section of the wrong type");
  }
  auto found = placed.find(*section);
  if (found == placed.end()) found = placed.emplace(*section, append_vertices(file, *section, out)).first;
  const Placed vertices = found->second;

  const formats::Rw4IndexBuffer indices = formats::read_rw4_index_buffer(follow(file, mesh.index_buffer, formats::kRw4IndexBuffer));
  if (indices.format != kIndex16 && indices.format != kIndex32) throw FormatError("part mesh: the indices are not 16 or 32-bit");
  const std::span<const std::uint8_t> index_data = follow(file, indices.data, formats::kRw4BaseResource);
  const std::size_t index_size = indices.format == kIndex16 ? 2 : 4;
  const std::size_t available = index_data.size() / index_size;
  if (mesh.index_count % 3 != 0 || mesh.first_index > available || mesh.index_count > available - mesh.first_index) {
    throw FormatError("part mesh: the mesh's indices do not fit the index buffer");
  }
  for (std::size_t i = 0; i < mesh.index_count; ++i) {
    const std::uint8_t* bytes = &index_data[(mesh.first_index + i) * index_size];
    std::uint32_t index = bytes[0] | std::uint32_t{bytes[1]} << 8;
    if (index_size == 4) index |= std::uint32_t{bytes[2]} << 16 | std::uint32_t{bytes[3]} << 24;
    // An index counts from the start of the vertex buffer.
    if (index >= vertices.count) throw FormatError("part mesh: an index is past the last vertex");
    out.indices.push_back(static_cast<std::uint32_t>(vertices.base + index));
  }
}

}  // namespace

PartMesh read_part_mesh(const Rw4File& file) {
  PartMesh out;
  bool any = false;
  std::map<std::size_t, Placed> placed;
  for (const formats::Rw4Section& section : file.sections) {
    if (section.type != formats::kRw4Mesh) continue;
    append_mesh(file, formats::read_rw4_mesh(section.data), out, placed);
    any = true;
  }
  if (!any) throw FormatError("part mesh: the file has no mesh");
  return out;
}

}  // namespace spode::assets
