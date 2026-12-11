// Usage: spode_part_test <scratch directory>
// Writes small packages into the directory and looks parts up in them.
#include "spode/assets/part.hpp"

#include <cstdint>
#include <cstdio>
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

using namespace spode::formats;
using spode::assets::find_part;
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

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  const std::filesystem::path root = argv[1];
  std::filesystem::remove_all(root);
  test_packages(root / "packages");
  test_parts(root / "parts");
  return check_result();
}
