// Checks that creation PNGs survive a round trip. Each PNG is decoded all the
// way (image, hidden or chunk data, decompression, header, model) and encoded again
// from what was decoded, and the result is compared byte for byte with the
// original. A PNG counts as a possible creation if it is 128x128 with 8-bit RGBA
// pixels and no chunks but the ones the game writes; one of those that cannot
// be read is a failure. Takes packages, PNG
// files, and directories that are searched for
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
#include <string_view>
#include <vector>

#include "spode/formats/adventure_model.hpp"
#include "spode/formats/creation_data.hpp"
#include "spode/formats/creation_png.hpp"
#include "spode/formats/dbpf.hpp"
#include "spode/formats/format_error.hpp"
#include "spode/formats/png.hpp"
#include "spode/formats/spore_model.hpp"

namespace fs = std::filesystem;
using namespace spode::formats;
using Bytes = std::vector<std::uint8_t>;

namespace {

constexpr std::uint32_t kPngResourceType = 0x2F7D0004;

struct Totals {
  std::uint64_t containers = 0, pngs = 0, other_pngs = 0, foreign_pngs = 0, no_creation = 0, creations = 0, identical = 0, failed = 0;
  std::uint64_t in_pixels = 0, in_chunk = 0, cut_off = 0;
  std::map<std::uint32_t, std::uint64_t> versions, types;
  std::uint64_t xml_models = 0, blocks = 0, paints = 0, handles = 0, adventures = 0, properties = 0, package_resources = 0;
};

// Reads a creation's model into its fields and writes it again from them. An adventure's package is
// read too, to check that it is one, but is written back as it was.
Bytes rewrite_model(const CreationData& data, Totals& totals) {
  if (data.header.key.type == kAdventureType) {
    const AdventureModel model = read_adventure_model(data.model);
    std::istringstream package(std::string(model.package.begin(), model.package.end()));
    totals.package_resources += read_dbpf(package).entries.size();
    ++totals.adventures;
    totals.properties += model.properties.properties.size();
    return write_adventure_model(model);
  }
  const SporeModel model = read_spore_model(data.model);
  ++totals.xml_models;
  totals.blocks += model.blocks.size();
  for (const ModelBlock& block : model.blocks) {
    totals.paints += block.paints.size();
    totals.handles += block.handles.size();
  }
  return write_spore_model(model);
}

enum class Outcome { NotCreation, Ok };

// True if the file starts as a creation PNG does: the PNG signature, then a header chunk for a 128x128
// image with 8-bit RGBA pixels. Anything else is certainly not a creation.
bool has_creation_header(const Bytes& file) {
  static constexpr std::uint8_t kStart[26] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n', 0, 0, 0, 13, 'I', 'H', 'D', 'R',
                                              0,    0,   0,   128, 0,    0,    0,    128,  8, 6};
  return file.size() >= sizeof kStart && std::equal(std::begin(kStart), std::end(kStart), file.begin());
}

// True if a chunk other than the header and image data comes before the end marker. The game writes no
// such chunk into a creation PNG, so a file with one came from another program. Only chunk lengths and
// names are looked at; a file too damaged to walk is left for read_png() to report.
bool has_foreign_chunk(const Bytes& file) {
  std::size_t at = 8;
  while (file.size() - at >= 12) {
    const std::string_view type(reinterpret_cast<const char*>(file.data()) + at + 4, 4);
    if (type == "IEND") return false;
    if (type != "IHDR" && type != "IDAT") return true;
    const std::size_t size = std::size_t{file[at]} << 24 | std::size_t{file[at + 1]} << 16 | std::size_t{file[at + 2]} << 8 | file[at + 3];
    if (size > file.size() - at - 12) return false;
    at += 12 + size;
  }
  return false;
}

// Round-trips one PNG. Throws if it may be a creation and does not come back identical.
Outcome check_png(const Bytes& file, Totals& totals) {
  ++totals.pngs;
  if (!has_creation_header(file)) {
    ++totals.other_pngs;
    return Outcome::NotCreation;
  }
  if (has_foreign_chunk(file)) {
    ++totals.foreign_pngs;
    return Outcome::NotCreation;
  }
  const PngImage image = read_png(file);  // from here on, a file that cannot be read is a failure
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
    CreationData data = read_creation_data(creation->data);
    data.model = rewrite_model(data, totals);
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
      ++totals.failed;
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
        } catch (const FormatError& error) {
          ++creations;
          if (++failed == 1) problem = "first failure: " + label.str() + error.what();
          continue;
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
            << "not creations: " << totals.other_pngs << " not 128x128 RGBA PNGs, " << totals.foreign_pngs
            << " with chunks the game does not write, " << totals.no_creation
            << " with no creation data\n"
            << "creations: " << totals.creations << ", byte-identical after decode and re-encode: " << totals.identical << '\n'
            << "128x128 RGBA PNGs that failed to decode or to come back identical: " << totals.failed << '\n'
            << "data hidden in the pixels: " << totals.in_pixels << ", in a chunk: " << totals.in_chunk
            << ", cut off (image only): " << totals.cut_off << '\n';
  for (const auto& [version, count] : totals.versions) std::cout << "header version " << version << ": " << count << '\n';
  for (const auto& [type, count] : totals.types) {
    std::cout << "type 0x" << std::hex << std::setw(8) << std::setfill('0') << type << std::dec << ": " << count << '\n';
  }
  std::cout << "XML models: " << totals.xml_models << ", with " << totals.blocks << " blocks, " << totals.paints
            << " paints and " << totals.handles << " handles\n"
            << "adventure models: " << totals.adventures << ", with " << totals.properties << " properties and "
            << totals.package_resources << " package resources\n";
  if (totals.creations == 0 && all_ok) {
    std::cout << "no creations found\n";
    return 2;
  }
  std::cout << (all_ok ? "RESULT: pass\n" : "RESULT: fail\n");
  return all_ok ? 0 : 1;
}
