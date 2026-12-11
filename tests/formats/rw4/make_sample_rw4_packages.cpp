// Writes the packages and files the spode-rw4-roundtrip and spode-rw4-info tests run on.
// Usage: make_sample_rw4_packages <directory>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "spode/formats/dbpf.hpp"
#include "spode/formats/refpack.hpp"
#include "spode/formats/rw4.hpp"
#include "spode/formats/rw4_objects.hpp"

using namespace spode::formats;
using Bytes = std::vector<std::uint8_t>;

namespace {

// A package of resources, each stored compressed if `compress` says so.
std::string build(const std::vector<std::pair<ResourceKey, Bytes>>& resources, bool compress) {
  DbpfPackage package;
  std::vector<Bytes> stored;
  for (const auto& [key, bytes] : resources) {
    DbpfEntry entry;
    entry.key = key;
    entry.memory_size = static_cast<std::uint32_t>(bytes.size());
    stored.push_back(compress ? refpack_compress(bytes) : bytes);
    entry.stored_size = static_cast<std::uint32_t>(stored.back().size());
    entry.compression = compress ? kDbpfStoredRefPack : kDbpfStoredRaw;
    package.entries.push_back(entry);
  }
  std::ostringstream out;
  write_dbpf(out, package, [&](std::size_t i) { return stored[i]; });
  return out.str();
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  const std::filesystem::path root = argv[1];
  const auto save = [&](const std::filesystem::path& relative, const std::string& bytes) {
    std::filesystem::create_directories((root / relative).parent_path());
    std::ofstream(root / relative, std::ios::binary) << bytes;
  };

  // A model: one mesh with a vertex and an index buffer, a texture, a skeleton
  // and a list of two animations. Section 9 stands for a keyframe animation and
  // section 11 for a compiled state, types that are carried as raw bytes.
  Rw4VertexDescription description;
  description.vertex_size = 16;
  description.elements = {{0, 0, 2, 0, 0, 0, 0}, {0, 12, 5, 0, 3, 0, 2}};
  Rw4VertexBuffer vertices;
  vertices.description = 2;
  vertices.vertex_count = 4;
  vertices.vertex_size = 16;
  vertices.data = 0;
  Rw4IndexBuffer indices;
  indices.index_count = 6;
  indices.data = 1;
  Rw4Mesh mesh;
  mesh.index_buffer = 4;
  mesh.triangle_count = 2;
  mesh.index_count = 6;
  mesh.vertex_count = 4;
  mesh.vertex_buffers = {3};
  Rw4Raster raster;
  raster.format = 0x35545844;  // "DXT5"
  raster.width = 8;
  raster.height = 4;
  raster.mipmap_levels = 1;
  raster.data = 7;
  Rw4Skeleton skeleton;
  skeleton.id = 0x51;
  skeleton.bones = {{0x100, 0, -1}, {0x101, 0, 0}};
  Rw4Animations animations;
  animations.self_reference = 0x00800000;
  animations.entries = {{0x9000, 9}, {0x1000, kRw4NoReference}};
  Rw4MeshStateLink link;
  link.mesh = 5;
  link.states = {11};
  Rw4File model;
  model.types = {kRw4Raster, kRw4VertexDescription, kRw4VertexBuffer, kRw4IndexBuffer, kRw4Mesh, 0x2000B,
                 kRw4MeshStateLink, 0x70001, kRw4Skeleton, kRw4Animations};
  model.sections = {{kRw4BaseResource, 4, Bytes(64, 1)},
                    {kRw4BaseResource, 4, Bytes(12, 2)},
                    {kRw4VertexDescription, 4, write_rw4_vertex_description(description)},
                    {kRw4VertexBuffer, 4, write_rw4_vertex_buffer(vertices)},
                    {kRw4IndexBuffer, 4, write_rw4_index_buffer(indices)},
                    {kRw4Mesh, 4, write_rw4_mesh(mesh)},
                    {kRw4Raster, 4, write_rw4_raster(raster)},
                    {kRw4BaseResource, 4, Bytes(32, 3)},
                    {kRw4Skeleton, 4, write_rw4_skeleton(skeleton, 0)},
                    {0x70001, 16, Bytes(48, 4)},
                    {kRw4Animations, 4, write_rw4_animations(animations)},
                    {0x2000B, 16, Bytes(5, 5)},
                    {kRw4MeshStateLink, 4, write_rw4_mesh_state_link(link)}};
  model.sub_references = {{10, 8}};
  // The skeleton holds its own offset in the file, known once the rest is in place.
  model.sections[8].data = write_rw4_skeleton(skeleton, rw4_layout(model).section_offsets[8]);
  Rw4File texture;
  texture.kind = kRw4KindTexture;
  texture.types = {kRw4Raster};
  raster.data = 0;
  texture.sections = {{kRw4BaseResource, 4, Bytes(32, 4)}, {kRw4Raster, 4, write_rw4_raster(raster)}};
  const Bytes model_bytes = write_rw4(model), texture_bytes = write_rw4(texture);
  const Bytes other = {'n', 'o', 't', ' ', 'r', 'w', '4'};

  // Two RW4 files beside a resource of another type, compressed and not.
  const std::vector<std::pair<ResourceKey, Bytes>> good = {
      {{kRw4ResourceType, 1, 0xA0}, model_bytes}, {{0x1234, 1, 0xB0}, other}, {{kRw4ResourceType, 1, 0xC0}, texture_bytes}};
  save("good/a.package", build(good, true));
  save("good/nested/B.PACKAGE", build(good, false));
  // One RW4 file with a nonzero byte in the padding between two sections,
  // which the file's reader refuses.
  Bytes padded = model_bytes;
  padded[rw4_layout(model).section_offsets[11] + 6] = 1;
  save("bad/a.package", build({{{kRw4ResourceType, 1, 0xA0}, padded}, {{kRw4ResourceType, 1, 0xC0}, texture_bytes}}, true));
  // A file that reads, with a mesh section four bytes short and so no buffer
  // for its count of one; and one whose vertex buffer refers to a section
  // that does not exist.
  Rw4File short_mesh = model;
  short_mesh.sections[5].data.resize(36);
  Rw4File dangling = model;
  vertices.data = 99;
  dangling.sections[3].data = write_rw4_vertex_buffer(vertices);
  save("bad-sections/a.package", build({{{kRw4ResourceType, 1, 0xA0}, write_rw4(short_mesh)}}, false));
  save("bad-sections/b.package", build({{{kRw4ResourceType, 1, 0xB0}, write_rw4(dangling)}}, false));
  // Loose files for spode-rw4-info.
  const auto as_text = [](const Bytes& bytes) { return std::string(bytes.begin(), bytes.end()); };
  save("loose/model.rw4", as_text(model_bytes));
  save("loose/texture.rw4", as_text(texture_bytes));
  save("loose/short-mesh.rw4", as_text(write_rw4(short_mesh)));
  save("none/a.package", build({{{0x1234, 1, 0xB0}, other}}, false));
  save("garbage/a.package", "this is not a package");
  return 0;
}
