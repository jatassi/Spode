// Writes the packages the spode-rw4-roundtrip tests run on.
// Usage: make_sample_rw4_packages <directory>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

#include "spode/formats/dbpf.hpp"
#include "spode/formats/refpack.hpp"
#include "spode/formats/rw4.hpp"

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

  Rw4File model;
  model.types = {0x20005, 0x2000B};
  model.sections = {{0x2000B, 16, Bytes(5, 1)}, {kRw4BaseResource, 4, Bytes(300, 2)}, {0x20005, 4, Bytes(2, 3)}};
  model.sub_references = {{2, 1}};
  Rw4File texture;
  texture.kind = kRw4KindTexture;
  texture.types = {0x20003};
  texture.sections = {{kRw4BaseResource, 4, Bytes(64, 4)}, {0x20003, 4, Bytes(32, 5)}};
  const Bytes model_bytes = write_rw4(model), texture_bytes = write_rw4(texture);
  const Bytes other = {'n', 'o', 't', ' ', 'r', 'w', '4'};

  // Two RW4 files beside a resource of another type, compressed and not.
  const std::vector<std::pair<ResourceKey, Bytes>> good = {
      {{kRw4ResourceType, 1, 0xA0}, model_bytes}, {{0x1234, 1, 0xB0}, other}, {{kRw4ResourceType, 1, 0xC0}, texture_bytes}};
  save("good/a.package", build(good, true));
  save("good/nested/B.PACKAGE", build(good, false));
  // One RW4 file with a nonzero byte in the padding between two sections.
  Bytes padded = model_bytes;
  padded[rw4_layout(model).section_offsets[0] + 6] = 1;
  save("bad/a.package", build({{{kRw4ResourceType, 1, 0xA0}, padded}, {{kRw4ResourceType, 1, 0xC0}, texture_bytes}}, true));
  save("none/a.package", build({{{0x1234, 1, 0xB0}, other}}, false));
  save("garbage/a.package", "this is not a package");
  return 0;
}
