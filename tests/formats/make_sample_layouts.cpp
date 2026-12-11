// Writes the packages the spode-spui tests run on.
// Usage: make_sample_layouts <directory>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "spode/formats/dbpf.hpp"
#include "spode/formats/name_hash.hpp"
#include "spode/formats/refpack.hpp"
#include "spode/formats/spui.hpp"

using namespace spode::formats;
using Bytes = std::vector<std::uint8_t>;

namespace {

// A package of the given resources, each with its type and instance; `compressed` picks the ones to
// store compressed.
struct Resource {
  std::uint32_t type;
  std::uint32_t instance;
  Bytes bytes;
  bool compressed = false;
};

std::string build(const std::vector<Resource>& resources) {
  std::vector<Bytes> stored;
  DbpfPackage package;
  for (const Resource& resource : resources) {
    stored.push_back(resource.compressed ? refpack_compress(resource.bytes) : resource.bytes);
    DbpfEntry entry;
    entry.key = {resource.type, 0x40464200, resource.instance};
    entry.stored_size = static_cast<std::uint32_t>(stored.back().size());
    entry.memory_size = static_cast<std::uint32_t>(resource.bytes.size());
    if (resource.compressed) entry.compression = kDbpfStoredRefPack;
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

  // A window with a caption and one child, which has a structure property.
  SpuiFile window;
  window.atlases = {{1, 2, 3}};
  window.objects.resize(2);
  window.objects[0].class_id = 0xC1;
  window.objects[0].properties = {{0x31, std::vector<std::array<float, 4>>{{0, 0, 80, 60}}},
                                  {0x32, SpuiStructs{0x7A, {SpuiStruct{{{1, std::vector<float>{0.5f}}}}}}},
                                  {0x33, std::vector<SpuiReference>{{0}}}};
  window.objects[1].class_id = 0xC0;
  window.objects[1].root = true;
  window.objects[1].properties = {{0x30, std::vector<SpuiText>{{false, 0, 0, u"Root"}}},
                                  {0x33, std::vector<SpuiReference>{{1}}}};
  // A layout with many like objects, so that it is worth compressing.
  SpuiFile many;
  many.objects.resize(40);
  for (SpuiObject& object : many.objects) object.properties = {{0x34, std::vector<std::uint32_t>{7, 7, 7, 7}}};
  many.objects[0].root = true;

  const Bytes first = write_spui(window), second = write_spui(many);
  const Bytes other = {'h', 'e', 'l', 'l', 'o'};
  const std::uint32_t named = hash_name("SampleLayout");
  save("good/a.package", build({{kSpuiResourceType, 0xB0, first},
                                {kSpuiResourceType, named, second, true},
                                {9, 0xB0, other}}));
  save("good/nested/B.PACKAGE", build({{kSpuiResourceType, 0xB1, first}}));
  save("good/ignored.txt", "not a package");
  // A layout with its last byte missing, beside one that is whole.
  Bytes cut = first;
  cut.pop_back();
  save("bad/a.package", build({{kSpuiResourceType, 0xB0, cut}, {kSpuiResourceType, 0xB1, first}}));
  save("none/a.package", build({{9, 0xB0, other}}));
  save("garbage/a.package", "this is not a package");
  return 0;
}
