// Checks that creation PNGs survive a round trip. Each PNG is decoded all the
// way (image, hidden or chunk data, decompression, header) and encoded again
// from what was decoded, and the result is compared byte for byte with the
// original. Takes packages, PNG files, and directories that are searched for
// both. Prints one line per package or loose file and a summary; only file
// names are printed, never the directories they were found in.
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "spode/formats/creation_data.hpp"
#include "spode/formats/creation_png.hpp"
#include "spode/formats/dbpf.hpp"
#include "spode/formats/format_error.hpp"
#include "spode/formats/png.hpp"

namespace fs = std::filesystem;
using namespace spode::formats;
using Bytes = std::vector<std::uint8_t>;

namespace {

constexpr std::uint32_t kPngResourceType = 0x2F7D0004;

struct Totals {
  std::uint64_t containers = 0, pngs = 0, other_pngs = 0, no_creation = 0, creations = 0, identical = 0;
  std::uint64_t in_pixels = 0, in_chunk = 0, cut_off = 0;
  std::map<std::uint32_t, std::uint64_t> versions, types;
};

enum class Outcome { NotCreation, Ok };

// Round-trips one PNG. Throws if it carries a creation that does not come back identical.
Outcome check_png(const Bytes& file, Totals& totals) {
  ++totals.pngs;
  PngImage image;
  try {
    image = read_png(file);
  } catch (const FormatError&) {
    ++totals.other_pngs;  // not the kind of PNG the game writes for a creation
    return Outcome::NotCreation;
  }
  const std::optional<Creation> creation = read_creation(image);
  if (!creation) {
    ++totals.no_creation;
    return Outcome::NotCreation;
  }
  ++totals.creations;
  ++(creation->storage == CreationStorage::Pixels ? totals.in_pixels
     : creation->storage == CreationStorage::Chunk ? totals.in_chunk : totals.cut_off);
  Creation rebuilt = *creation;
  if (creation->storage != CreationStorage::CutOff) {
    const CreationData data = read_creation_data(creation->data);
    rebuilt.data = write_creation_data(data);  // a difference here shows in the PNG comparison below
    ++totals.versions[data.header.version];
    ++totals.types[data.header.key.type];
  }
  if (write_png(write_creation(rebuilt)) != file) throw std::runtime_error("the rewritten PNG differs");
  ++totals.identical;
  return Outcome::Ok;
}

std::string lower_extension(const fs::path& path) {
  std::string extension = path.extension().string();
  std::transform(extension.begin(), extension.end(), extension.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return extension;
}

// Checks a package's PNG resources, or one PNG file. Returns true if no creation failed.
bool check_file(const fs::path& path, const std::string& name, Totals& totals) {
  ++totals.containers;
  std::uint64_t creations = 0, failed = 0;
  std::string problem;
  const auto check = [&](const Bytes& png, const std::string& label) {
    try {
      if (check_png(png, totals) == Outcome::Ok) ++creations;
    } catch (const std::exception& error) {
      ++creations;
      if (++failed == 1) problem = "first failure: " + label + error.what();
    }
  };
  try {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open the file");
    if (lower_extension(path) == ".package") {
      const DbpfPackage package = read_dbpf(in);
      for (const DbpfEntry& entry : package.entries) {
        if (entry.key.type != kPngResourceType) continue;
        std::ostringstream label;
        label << "instance 0x" << std::hex << entry.key.instance << ", ";
        Bytes png;
        try {
          png = read_resource(in, entry);
        } catch (const FormatError&) {
          continue;  // spode-dbpf-roundtrip reports resources that do not decode
        }
        check(png, label.str());
      }
    } else {
      check(Bytes(std::istreambuf_iterator<char>(in), {}), "");
    }
  } catch (const std::exception& error) {
    problem = error.what();
  }
  std::cout << (problem.empty() ? "ok    " : "FAIL  ") << name << ": " << creations << " creations";
  if (failed > 0) std::cout << ", " << failed << " failed";
  if (!problem.empty()) std::cout << ". " << problem;
  std::cout << '\n';
  return problem.empty();
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "usage: spode-creation-roundtrip <package, PNG file or directory>...\n"
                 "Directories are searched for *.package and *.png files.\n";
    return 2;
  }
  Totals totals;
  bool all_ok = true;
  try {
    for (int i = 1; i < argc; ++i) {
      const fs::path root = argv[i];
      if (!fs::is_directory(root)) {
        all_ok &= check_file(root, root.filename().string(), totals);
        continue;
      }
      std::vector<fs::path> found;
      for (const auto& item : fs::recursive_directory_iterator(root)) {
        const std::string extension = lower_extension(item.path());
        if (item.is_regular_file() && (extension == ".package" || extension == ".png")) found.push_back(item.path());
      }
      std::sort(found.begin(), found.end());
      for (const fs::path& path : found) all_ok &= check_file(path, path.lexically_relative(root).generic_string(), totals);
    }
  } catch (const fs::filesystem_error& error) {
    std::cerr << "error: " << error.code().message() << '\n';
    return 2;
  }

  std::cout << "\nfiles: " << totals.containers << ", PNGs: " << totals.pngs << '\n'
            << "not creations: " << totals.other_pngs << " PNGs of another kind, " << totals.no_creation
            << " with no creation data\n"
            << "creations: " << totals.creations << ", byte-identical after decode and re-encode: " << totals.identical << '\n'
            << "data hidden in the pixels: " << totals.in_pixels << ", in a chunk: " << totals.in_chunk
            << ", cut off (image only): " << totals.cut_off << '\n';
  for (const auto& [version, count] : totals.versions) std::cout << "header version " << version << ": " << count << '\n';
  for (const auto& [type, count] : totals.types) {
    std::cout << "type 0x" << std::hex << std::setw(8) << std::setfill('0') << type << std::dec << ": " << count << '\n';
  }
  if (totals.creations == 0 && all_ok) {
    std::cout << "no creations found\n";
    return 2;
  }
  std::cout << (all_ok ? "RESULT: pass\n" : "RESULT: fail\n");
  return all_ok ? 0 : 1;
}
