// Writes the packages the spode-dbpf-roundtrip tests run on.
// Usage: make_sample_packages <directory>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "spode/formats/creation_data.hpp"
#include "spode/formats/creation_png.hpp"
#include "spode/formats/dbpf.hpp"
#include "spode/formats/png.hpp"
#include "spode/formats/prop.hpp"
#include "spode/formats/refpack.hpp"

using namespace spode::formats;
using Bytes = std::vector<std::uint8_t>;

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  const std::filesystem::path root = argv[1];

  const Bytes hello = {'h', 'e', 'l', 'l', 'o'};
  const Bytes packed = refpack_compress(Bytes(300, std::uint8_t{'z'}));
  const auto build = [&](const Bytes& second) {
    DbpfPackage package;
    package.raw_header.assign(kDbpfHeaderSize, 0x5A);  // unknown header bytes must survive
    DbpfEntry a, b;
    a.key = {1, 2, 3};
    a.stored_size = a.memory_size = static_cast<std::uint32_t>(hello.size());
    b.key = {4, 5, 6};
    b.stored_size = static_cast<std::uint32_t>(second.size());
    b.memory_size = 300;
    b.compression = kDbpfStoredRefPack;
    package.entries = {a, b};
    std::ostringstream out;
    write_dbpf(out, package, [&](std::size_t i) { return i == 0 ? hello : second; });
    return out.str();
  };
  const auto read_back = [](const std::string& bytes) {
    std::istringstream in(bytes);
    return read_dbpf(in);
  };
  const auto save = [&](const std::filesystem::path& relative, const std::string& bytes) {
    std::filesystem::create_directories((root / relative).parent_path());
    std::ofstream(root / relative, std::ios::binary) << bytes;
  };

  const std::string good = build(packed);
  save("good/a.package", good);
  save("good/nested/B.PACKAGE", good);
  save("good/ignored.txt", "not a package");
  // Bytes after the index: reading works, but writing back cannot reproduce them.
  save("trailing/a.package", good + "x");
  // Laid out as the game's packages are: resources out of index order, with
  // bytes that no entry refers to before them and before the index.
  DbpfPackage reordered = read_back(good);
  reordered.entries[1].offset = 100;
  reordered.entries[0].offset = 100 + packed.size();
  reordered.index_offset = 105 + packed.size() + 3;
  std::ostringstream out;
  write_dbpf_in_place(
      out, reordered, [&](std::size_t i) { return i == 0 ? hello : packed; },
      [](std::uint64_t, std::uint64_t size) { return Bytes(static_cast<std::size_t>(size), std::uint8_t{'u'}); });
  save("good/reordered.package", out.str());
  // A compressed resource that does not decode, in a package that otherwise round-trips.
  Bytes corrupt = packed;
  corrupt[4] = 200;  // declares the wrong size
  save("corrupt/a.package", build(corrupt));
  save("garbage/a.package", "this is not a package");

  // Packages for spode-prop-roundtrip: two PROP files, one of them compressed,
  // beside a resource of another type; and one PROP file that does not parse.
  Property number, key;
  number.id = 1;
  number.type = PropType::Int32;
  number.flags = 0x001C;
  number.values = std::vector<std::int32_t>(100, 7);
  key.id = 2;
  key.type = PropType::Key;
  key.values = std::vector<PropKey>{{1, 2, 3}};
  key.padding = {0xDE, 0xAD, 0xBE, 0xEF};
  const Bytes props = write_prop(PropertyList{{number, key}});
  const auto build_props = [&](const Bytes& first) {
    const std::vector<Bytes> stored = {first, refpack_compress(props), hello};
    DbpfPackage package;
    for (std::size_t i = 0; i < stored.size(); ++i) {
      DbpfEntry entry;
      entry.key = {i < 2 ? kPropResourceType : 9, 0, static_cast<std::uint32_t>(0xA0 + i)};
      entry.stored_size = entry.memory_size = static_cast<std::uint32_t>(stored[i].size());
      package.entries.push_back(entry);
    }
    package.entries[1].memory_size = static_cast<std::uint32_t>(props.size());
    package.entries[1].compression = kDbpfStoredRefPack;
    std::ostringstream packed_out;
    write_dbpf(packed_out, package, [&](std::size_t i) { return stored[i]; });
    return packed_out.str();
  };
  save("props-good/a.package", build_props(props));
  Bytes cut = props;
  cut.pop_back();
  save("props-bad/a.package", build_props(cut));

  // Packages for spode-creation-roundtrip. The good one holds a creation with its data hidden in the
  // pixels, one with its data in a chunk, a PNG with no creation, a PNG of another size, and a resource
  // that is not a PNG. The bad one's first creation has a header the reader does not accept.
  Creation creation;
  creation.rgba.assign(kCreationSide * kCreationSide * 4, 0x80);
  CreationData data;
  data.header.version = 5;
  data.header.key.type = 0x1234;
  data.header.name = "Sample";
  data.model = {'<', 'm', '/', '>'};
  creation.data = write_creation_data(data);
  const Bytes in_pixels = write_png(write_creation(creation));
  creation.data[5 + 3] = '4';  // version 4
  const Bytes bad_header = write_png(write_creation(creation));
  creation.storage = CreationStorage::Chunk;
  data.header.version = 6;
  data.header.parent_id = 7;
  creation.data = write_creation_data(data);
  const Bytes in_chunk = write_png(write_creation(creation));
  PngImage plain;
  plain.width = plain.height = kCreationSide;
  plain.rgba.assign(creation.rgba.size(), 0x80);
  PngImage small;
  small.width = small.height = 2;
  small.rgba.assign(16, 0x80);
  const auto build_pngs = [&](const Bytes& first) {
    const std::vector<Bytes> stored = {first, in_chunk, write_png(plain), write_png(small), hello, hello};
    DbpfPackage package;
    for (std::size_t i = 0; i < stored.size(); ++i) {
      DbpfEntry entry;
      // The last resource has the PNG type but is not a PNG.
      entry.key = {i == 4 ? 9u : 0x2F7D0004u, 0, static_cast<std::uint32_t>(0xC0 + i)};
      entry.stored_size = entry.memory_size = static_cast<std::uint32_t>(stored[i].size());
      package.entries.push_back(entry);
    }
    std::ostringstream packed_out;
    write_dbpf(packed_out, package, [&](std::size_t i) { return stored[i]; });
    return packed_out.str();
  };
  save("creations-good/a.package", build_pngs(in_pixels));
  save("creations-good/loose.PNG", std::string(in_pixels.begin(), in_pixels.end()));
  save("creations-bad/a.package", build_pngs(bad_header));
  return 0;
}
