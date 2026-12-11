// Two checks on SPUI files, the layouts of the game's screens.
//
// "roundtrip" reads every SPUI resource in the given packages, writes it back
// from what was read, and compares the result byte for byte with the original.
// It prints one line per package and a summary; only file names are printed,
// never the directories they were found in.
//
// "dump" prints one layout from a package as a tree.
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

#include "spode/formats/dbpf.hpp"
#include "spode/formats/name_hash.hpp"
#include "spode/formats/spui.hpp"
#include "spode/formats/spui_dump.hpp"

namespace fs = std::filesystem;
using namespace spode::formats;

namespace {

struct Totals {
  std::uint64_t packages = 0, files = 0, identical = 0, objects = 0, roots = 0, properties = 0;
  std::uint64_t images = 0, atlases = 0, hit_masks = 0;
  // Properties by type code, structures' own properties included.
  std::map<std::uint16_t, std::uint64_t> types;
  // Structure properties by the value of the field whose meaning is unknown.
  std::map<std::uint32_t, std::uint64_t> struct_fields;
};

void count(const std::vector<SpuiProperty>& properties, Totals& totals) {
  totals.properties += properties.size();
  for (const SpuiProperty& property : properties) {
    ++totals.types[static_cast<std::uint16_t>(property.type())];
    if (const SpuiStructs* structs = std::get_if<SpuiStructs>(&property.values)) {
      ++totals.struct_fields[structs->unknown];
      for (const SpuiStruct& item : structs->items) count(item.properties, totals);
    }
  }
}

std::string hex(std::uint32_t value) {
  std::ostringstream out;
  out << "0x" << std::hex << std::setw(8) << std::setfill('0') << value;
  return out.str();
}

// Returns true if every SPUI resource in the package round-trips.
bool check_package(const fs::path& path, const std::string& name, Totals& totals) {
  ++totals.packages;
  std::uint64_t files = 0, failed = 0;
  std::string problem;
  try {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open the file");
    const DbpfPackage package = read_dbpf(in);
    for (const DbpfEntry& entry : package.entries) {
      if (entry.key.type != kSpuiResourceType) continue;
      ++files;
      try {
        const std::vector<std::uint8_t> original = read_resource(in, entry);
        const SpuiFile file = read_spui(original);
        if (write_spui(file) != original) throw std::runtime_error("the rewritten file differs");
        totals.images += file.images.size();
        totals.atlases += file.atlases.size();
        totals.hit_masks += file.hit_masks.size();
        totals.objects += file.objects.size();
        for (const SpuiObject& object : file.objects) {
          totals.roots += object.root ? 1 : 0;
          count(object.properties, totals);
        }
      } catch (const std::exception& error) {
        if (++failed == 1) problem = "first failure: instance " + hex(entry.key.instance) + ", " + error.what();
      }
    }
  } catch (const std::exception& error) {
    problem = error.what();
  }
  totals.files += files;
  totals.identical += files - failed;
  std::cout << (problem.empty() ? "ok    " : "FAIL  ") << name << ": " << files << " SPUI files";
  if (failed > 0) std::cout << ", " << failed << " failed";
  if (!problem.empty()) std::cout << "; " << problem;
  std::cout << '\n';
  return problem.empty();
}

bool is_package(const fs::path& path) {
  std::string extension = path.extension().string();
  std::transform(extension.begin(), extension.end(), extension.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return extension == ".package";
}

int roundtrip(const std::vector<std::string>& roots) {
  Totals totals;
  bool all_ok = true;
  try {
    for (const std::string& argument : roots) {
      const fs::path root = argument;
      if (!fs::is_directory(root)) {
        all_ok &= check_package(root, root.filename().string(), totals);
        continue;
      }
      std::vector<fs::path> found;
      for (const auto& item : fs::recursive_directory_iterator(root)) {
        if (item.is_regular_file() && is_package(item.path())) found.push_back(item.path());
      }
      std::sort(found.begin(), found.end());
      for (const fs::path& path : found) {
        all_ok &= check_package(path, path.lexically_relative(root).generic_string(), totals);
      }
    }
  } catch (const fs::filesystem_error& error) {
    std::cerr << "error: " << error.code().message() << '\n';
    return 2;
  }

  std::cout << "\npackages: " << totals.packages << ", SPUI files: " << totals.files
            << ", byte-identical after rewrite: " << totals.identical << '\n'
            << "images: " << totals.images << ", atlases: " << totals.atlases << ", hit masks: " << totals.hit_masks
            << '\n'
            << "objects: " << totals.objects << ", roots: " << totals.roots << ", properties: " << totals.properties
            << '\n';
  for (const auto& [type, uses] : totals.types) std::cout << "type " << type << ": " << uses << " properties\n";
  for (const auto& [field, uses] : totals.struct_fields) {
    std::cout << "structure field " << hex(field) << ": " << uses << " properties\n";
  }
  if (totals.files == 0 && all_ok) {
    std::cout << "no SPUI files found\n";
    return 2;
  }
  std::cout << (all_ok ? "RESULT: pass\n" : "RESULT: fail\n");
  return all_ok ? 0 : 1;
}

// A layout is asked for by name, which is hashed, or by ID as 0x and hexadecimal digits.
std::uint32_t instance_of(const std::string& text) {
  if (text.size() > 2 && text.size() <= 10 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X') &&
      std::all_of(text.begin() + 2, text.end(), [](unsigned char c) { return std::isxdigit(c) != 0; })) {
    return static_cast<std::uint32_t>(std::stoul(text.substr(2), nullptr, 16));
  }
  return hash_name(text);
}

int dump(const std::string& package_path, const std::string& layout) {
  const std::uint32_t instance = instance_of(layout);
  try {
    std::ifstream in(package_path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open the package");
    const DbpfPackage package = read_dbpf(in);
    int found = 0;
    for (const DbpfEntry& entry : package.entries) {
      if (entry.key.type != kSpuiResourceType || entry.key.instance != instance) continue;
      ++found;
      const std::string tree = dump_spui(read_spui(read_resource(in, entry)));
      std::cout << "layout " << hex(instance) << " in group " << hex(entry.key.group) << '\n' << tree;
    }
    if (found == 0) {
      std::cerr << "error: the package has no SPUI file with instance " << hex(instance) << '\n';
      return 1;
    }
  } catch (const std::exception& error) {
    std::cerr << "error: " << error.what() << '\n';
    return 1;
  }
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  const std::vector<std::string> arguments(argv + 1, argv + argc);
  if (arguments.size() >= 2 && arguments[0] == "roundtrip") {
    return roundtrip({arguments.begin() + 1, arguments.end()});
  }
  if (arguments.size() == 3 && arguments[0] == "dump") return dump(arguments[1], arguments[2]);
  std::cerr << "usage: spode-spui roundtrip <package or directory>...\n"
               "       spode-spui dump <package> <layout name or 0x instance ID>\n"
               "Directories are searched for *.package files.\n";
  return 2;
}
