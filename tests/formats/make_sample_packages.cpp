// Writes the packages the spode-dbpf-roundtrip tests run on.
// Usage: make_sample_packages <directory>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "spode/formats/dbpf.hpp"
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
  // Resources that are not where the writer puts them: one unused byte after
  // the header, with the index offset and both entries' offsets one higher.
  std::string shifted = good;
  shifted.insert(kDbpfHeaderSize, 1, '\0');
  for (const std::size_t at : {std::size_t{64}, shifted.size() - 2 * 28 + 12, shifted.size() - 28 + 12}) {
    shifted[at] = static_cast<char>(shifted[at] + 1);
  }
  save("shifted/a.package", shifted);
  // A compressed resource that does not decode, in a package that otherwise round-trips.
  Bytes corrupt = packed;
  corrupt[4] = 200;  // declares the wrong size
  save("corrupt/a.package", build(corrupt));
  save("garbage/a.package", "this is not a package");
  return 0;
}
