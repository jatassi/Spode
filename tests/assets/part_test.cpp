// Usage: spode_part_test <scratch directory>
// Writes small packages into the directory and looks parts up in them.
#include "spode/assets/part.hpp"

#include <cstdint>
#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "../formats/check.hpp"
#include "spode/assets/packages.hpp"
#include "spode/formats/format_error.hpp"
#include "spode/formats/name_hash.hpp"
#include "spode/formats/prop.hpp"
#include "spode/formats/refpack.hpp"
#include "spode/formats/rw4.hpp"
#include "spode/formats/rw4_objects.hpp"

using namespace spode::formats;
using spode::assets::find_part;
using spode::assets::load_part;
using spode::assets::Packages;
using spode::assets::Part;
using Bytes = std::vector<std::uint8_t>;

namespace {

void write_package(const std::filesystem::path& path, const std::vector<std::pair<ResourceKey, Bytes>>& resources,
                   bool compress = false) {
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
  std::filesystem::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary);
  write_dbpf(out, package, [&](std::size_t i) { return stored[i]; });
}

Property key_property(std::uint32_t id, const PropKey& key) {
  Property property;
  property.id = id;
  property.type = PropType::Key;
  property.values = std::vector<PropKey>{key};
  property.padding.assign(4, 0);
  return property;
}

// A part's property file: a model, and a texture if `texture` is not zero.
Bytes part_file(std::uint32_t model, std::uint32_t texture = 0) {
  PropertyList list;
  list.properties.push_back(key_property(spode::assets::kPropModelMeshLod0, {model, 0x2F4E681B, 0x77}));
  if (texture != 0) list.properties.push_back(key_property(spode::assets::kPropSkinpaintDiffuseTexture, {texture, 0x2F4E681B, 0x88}));
  return write_prop(list);
}

std::string message_of(const Packages& packages, const std::string& name) {
  try {
    find_part(packages, name);
  } catch (const std::runtime_error& error) {
    return error.what();
  }
  return "no error";
}

void test_packages(const std::filesystem::path& root) {
  const ResourceKey shared{1, 2, 3}, late{1, 2, 4}, other_group{1, 9, 3};
  write_package(root / "Data" / "b.package", {{shared, {'b'}}, {late, {'l', 'a', 't', 'e'}}, {other_group, {'o'}}}, true);
  write_package(root / "Data" / "A.PACKAGE", {{shared, {'a'}}});
  write_package(root / "Other" / "deep" / "c.package", {{shared, {'c'}}, {{1, 5, 3}, {'5'}}});
  std::ofstream(root / "Data" / "notes.txt") << "not a package";

  const Packages packages(root);
  // Packages are searched in the order of their paths: Data/A.PACKAGE first.
  const auto first = packages.find(shared);
  CHECK(first && first->bytes == Bytes{'a'} && first->package == root / "Data" / "A.PACKAGE" && first->key == shared);
  const auto second = packages.find(late);
  CHECK(second && (second->bytes == Bytes{'l', 'a', 't', 'e'}) && second->package == root / "Data" / "b.package");
  CHECK(!packages.find({1, 2, 5}));
  CHECK(!packages.find({2, 2, 3}));
  CHECK((packages.groups_of(1, 3) == std::vector<std::uint32_t>{2, 9, 5}));
  CHECK(packages.groups_of(1, 7).empty());

  CHECK_THROWS(Packages(root / "missing"), std::runtime_error);
  std::filesystem::create_directories(root / "empty");
  CHECK_THROWS(Packages(root / "empty"), std::runtime_error);
  std::filesystem::create_directories(root / "broken");
  std::ofstream(root / "broken" / "x.package") << "short";
  CHECK_THROWS(Packages(root / "broken"), FormatError);
}

void test_parts(const std::filesystem::path& root) {
  const std::uint32_t jaw = hash_name("jaw_01"), wheel = hash_name("wheel"), twin = hash_name("twin");
  CHECK(jaw == hash_name("JAW_01"));
  PropertyList no_model;
  no_model.properties.push_back(key_property(0x1234, {1, 2, 3}));
  write_package(root / "Data" / "parts.package",
                {{{kPropResourceType, 0x40, jaw}, part_file(0xAA, 0xBB)},
                 {{kPropResourceType, 0x50, wheel}, part_file(0xCC)},
                 // The same IDs as a part, but not a property file.
                 {{0x99, 0x40, wheel}, {1, 2, 3}},
                 // A property file with the jaw's ID that names no model.
                 {{kPropResourceType, 0x41, jaw}, write_prop(no_model)},
                 {{kPropResourceType, 0x40, twin}, part_file(0x01)},
                 {{kPropResourceType, 0x50, twin}, part_file(0x02)},
                 {{kPropResourceType, 0x60, 0xBAD}, {0, 0}}},
                true);
  // A patch that comes first in path order replaces the wheel.
  write_package(root / "Data" / "a_patch.package", {{{kPropResourceType, 0x50, wheel}, part_file(0xCD)}});
  const Packages packages(root);

  const Part part = find_part(packages, "Jaw_01");
  CHECK((part.properties == ResourceKey{kPropResourceType, 0x40, jaw}));
  CHECK(part.package == root / "Data" / "parts.package");
  CHECK((part.model == ResourceKey{0x2F4E681B, 0x77, 0xAA}));
  CHECK((part.diffuse_texture == ResourceKey{0x2F4E681B, 0x88, 0xBB}));

  const Part patched = find_part(packages, "wheel");
  CHECK(patched.package == root / "Data" / "a_patch.package");
  CHECK(patched.model.instance == 0xCD && !patched.diffuse_texture);

  // By ID, and with a group.
  char id[16];
  std::snprintf(id, sizeof id, "0x%X", static_cast<unsigned>(jaw));
  CHECK(find_part(packages, id).model.instance == 0xAA);
  CHECK(find_part(packages, "0x40!jaw_01").model.instance == 0xAA);
  CHECK(find_part(packages, "0x40!twin").model.instance == 0x01);
  CHECK(find_part(packages, "0x00000050!twin").model.instance == 0x02);

  CHECK(message_of(packages, "twin") ==
        "several parts are named twin; put one of these groups and \"!\" before the name: 0x00000040 0x00000050");
  char expected[128];
  std::snprintf(expected, sizeof expected, "no part is named nothing (no property file with instance ID 0x%08x names a model)",
                static_cast<unsigned>(hash_name("nothing")));
  CHECK(message_of(packages, "nothing") == expected);
  // The jaw's other property file names no model, and no property file is in group 0x99.
  CHECK(message_of(packages, "0x41!jaw_01").starts_with("no part is named 0x41!jaw_01 "));
  CHECK(message_of(packages, "0x99!wheel").starts_with("no part is named "));
  CHECK(message_of(packages, "forty!jaw_01") == "the group before \"!\" must be an ID such as 0x40626000");
  CHECK(message_of(packages, "0x123456789!jaw_01") == "the group before \"!\" must be an ID such as 0x40626000");
  CHECK(message_of(packages, "0x40!") == "the part's name is empty");
  CHECK(message_of(packages, "") == "the part's name is empty");
  // A property file that fits but cannot be read.
  CHECK_THROWS(find_part(packages, "0xBAD"), FormatError);
  // "0x" with anything but hexadecimal digits after it is a name like any other.
  CHECK(message_of(packages, "0xZZ").starts_with("no part is named 0xZZ "));
}

void put_float(Bytes& out, float value) {
  std::uint8_t bytes[4];
  std::memcpy(bytes, &value, 4);
  out.insert(out.end(), bytes, bytes + 4);
}

// A model file: a square of two triangles in the plane y = 0, each vertex a
// position and texture coordinates.
Rw4File square_model() {
  Rw4VertexDescription description;
  description.vertex_size = 20;
  description.elements = {{0, 0, 2, 0, 0, 0, 0}, {0, 12, 1, 0, 5, 0, 6}};
  Bytes vertex_data;
  for (const auto& [x, z] : {std::pair{-1.0f, -1.0f}, {1.0f, -1.0f}, {-1.0f, 1.0f}, {1.0f, 1.0f}}) {
    for (const float value : {x, 0.0f, z, (x + 1) / 2, (1 - z) / 2}) put_float(vertex_data, value);
  }
  Rw4VertexBuffer vertices;
  vertices.description = 2;
  vertices.vertex_count = 4;
  vertices.vertex_size = 20;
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
  Rw4File file;
  file.types = {kRw4VertexDescription, kRw4VertexBuffer, kRw4IndexBuffer, kRw4Mesh};
  file.sections = {{kRw4BaseResource, 4, vertex_data},
                   {kRw4BaseResource, 4, Bytes{0, 0, 1, 0, 2, 0, 2, 0, 1, 0, 3, 0}},
                   {kRw4VertexDescription, 4, write_rw4_vertex_description(description)},
                   {kRw4VertexBuffer, 4, write_rw4_vertex_buffer(vertices)},
                   {kRw4IndexBuffer, 4, write_rw4_index_buffer(indices)},
                   {kRw4Mesh, 4, write_rw4_mesh(mesh)}};
  return file;
}

// A texture file: two by two pixels in A8R8G8B8, red and green above blue and white.
Rw4File small_texture() {
  Rw4Raster raster;
  raster.format = kRasterA8R8G8B8;
  raster.width = raster.height = 2;
  raster.mipmap_levels = 1;
  raster.data = 0;
  Rw4File file;
  file.kind = kRw4KindTexture;
  file.types = {kRw4Raster};
  file.sections = {{kRw4BaseResource, 4, Bytes{0, 0, 255, 255, 0, 255, 0, 255, 255, 0, 0, 255, 255, 255, 255, 255}},
                   {kRw4Raster, 4, write_rw4_raster(raster)}};
  return file;
}

// The texture's package is left in `root` for the tests of the spode
// executable's view-part command, which run after this one.
void test_load(const std::filesystem::path& root) {
  const auto part = [](std::uint32_t model_type, std::uint32_t model, std::uint32_t texture) {
    PropertyList list;
    list.properties.push_back(key_property(spode::assets::kPropModelMeshLod0, {model, model_type, 0x77}));
    if (texture != 0) list.properties.push_back(key_property(spode::assets::kPropSkinpaintDiffuseTexture, {texture, kRw4ResourceType, 0x88}));
    return write_prop(list);
  };
  Rw4File no_raster = small_texture();
  no_raster.sections.pop_back();
  no_raster.types.clear();
  write_package(root / "Data" / "parts.package",
                {{{kPropResourceType, 0x40, hash_name("square")}, part(kRw4ResourceType, 0xAA, 0xBB)},
                 {{kPropResourceType, 0x40, hash_name("bare")}, part(kRw4ResourceType, 0xAA, 0)},
                 {{kPropResourceType, 0x40, hash_name("other_type")}, part(0x00E6BCE5, 0xAA, 0)},
                 {{kPropResourceType, 0x40, hash_name("no_model")}, part(kRw4ResourceType, 0xA1, 0)},
                 {{kPropResourceType, 0x40, hash_name("no_texture")}, part(kRw4ResourceType, 0xAA, 0xB1)},
                 {{kPropResourceType, 0x40, hash_name("empty_texture")}, part(kRw4ResourceType, 0xAA, 0xB2)},
                 {{kPropResourceType, 0x40, hash_name("texture_as_model")}, part(kRw4ResourceType, 0xAB, 0)},
                 {{kRw4ResourceType, 0x77, 0xAA}, write_rw4(square_model())},
                 {{kRw4ResourceType, 0x77, 0xAB}, write_rw4(small_texture())},
                 {{kRw4ResourceType, 0x88, 0xBB}, write_rw4(small_texture())},
                 {{kRw4ResourceType, 0x88, 0xB2}, write_rw4(no_raster)}},
                true);
  const Packages packages(root);
  const auto load = [&](const char* name) { return load_part(packages, find_part(packages, name)); };

  const spode::assets::LoadedPart square = load("square");
  CHECK(square.mesh.vertices.size() == 4 && square.mesh.indices.size() == 6 && square.mesh.has_uvs && !square.mesh.has_normals);
  CHECK((square.mesh.vertices[3].position == std::array<float, 3>{1, 0, 1}));
  CHECK((square.mesh.vertices[3].uv == std::array<float, 2>{1, 0}));
  CHECK(square.texture && square.texture->width == 2 && square.texture->height == 2);
  CHECK((square.texture->rgba == Bytes{255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255}));
  const spode::assets::LoadedPart bare = load("bare");
  CHECK(bare.mesh == square.mesh && !bare.texture);

  const auto message = [&](const char* name) -> std::string {
    try {
      load(name);
    } catch (const FormatError&) {
      return "format error";
    } catch (const std::runtime_error& error) {
      return error.what();
    }
    return "no error";
  };
  CHECK(message("other_type") ==
        "the part's model (group 0x00000077, instance 0x000000aa) is not an RW4 file but of type 0x00e6bce5, which is not read yet");
  CHECK(message("no_model") == "the part's model (group 0x00000077, instance 0x000000a1) is not in the packages");
  CHECK(message("no_texture") == "the part's texture (group 0x00000088, instance 0x000000b1) is not in the packages");
  CHECK(message("empty_texture") == "format error");
  CHECK(message("texture_as_model") == "format error");
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  const std::filesystem::path root = argv[1];
  std::filesystem::remove_all(root);
  test_packages(root / "packages");
  test_parts(root / "parts");
  test_load(root / "view");
  return check_result();
}
