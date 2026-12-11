// Checks that PROP files survive a round trip: every PROP resource in the given
// packages is read, written back from what was read, and compared byte for byte
// with the original. Prints one line per package and a summary; only file
// names are printed, never the directories they were found in.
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
#include "spode/formats/prop.hpp"

namespace fs = std::filesystem;
using namespace spode::formats;

namespace {

struct Totals {
  std::uint64_t packages = 0, files = 0, identical = 0, properties = 0;
  // Properties and values by type, single values and arrays apart.
  struct Use {
    std::uint64_t single = 0, arrays = 0, array_values = 0;
  };
  std::map<std::uint16_t, Use> types;
  std::map<std::uint16_t, std::uint64_t> flags;
};

// Returns true if every PROP resource in the package round-trips.
bool check_package(const fs::path& path, const std::string& name, Totals& totals) {
  ++totals.packages;
  std::uint64_t files = 0, failed = 0;
  std::string problem;
  try {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open the file");
    const DbpfPackage package = read_dbpf(in);
    for (const DbpfEntry& entry : package.entries) {
      if (entry.key.type != kPropResourceType) continue;
      ++files;
      try {
        const std::vector<std::uint8_t> original = read_resource(in, entry);
        const PropertyList list = read_prop(original);
        if (write_prop(list) != original) throw std::runtime_error("the rewritten file differs");
        totals.properties += list.properties.size();
        for (const Property& property : list.properties) {
          Totals::Use& use = totals.types[static_cast<std::uint16_t>(property.type)];
          ++(property.is_array() ? use.arrays : use.single);
          if (property.is_array()) use.array_values += std::visit([](const auto& v) { return v.size(); }, property.values);
          ++totals.flags[property.flags];
        }
      } catch (const std::exception& error) {
        if (++failed == 1) {
          std::ostringstream first;
          first << "first failure: instance 0x" << std::hex << entry.key.instance << ", " << error.what();
          problem = first.str();
        }
      }
    }
  } catch (const std::exception& error) {
    problem = error.what();
  }
  totals.files += files;
  totals.identical += files - failed;
  std::cout << (problem.empty() ? "ok    " : "FAIL  ") << name << ": " << files << " PROP files";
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

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "usage: spode-prop-roundtrip <package or directory>...\n"
                 "Directories are searched for *.package files.\n";
    return 2;
  }
  Totals totals;
  bool all_ok = true;
  try {
    for (int i = 1; i < argc; ++i) {
      const fs::path root = argv[i];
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

  std::cout << "\npackages: " << totals.packages << ", PROP files: " << totals.files
            << ", byte-identical after rewrite: " << totals.identical << '\n'
            << "properties: " << totals.properties << '\n';
  for (const auto& [type, use] : totals.types) {
    std::cout << "type 0x" << std::hex << std::setw(2) << std::setfill('0') << type << std::dec << ": " << use.single
              << " single, " << use.arrays << " arrays holding " << use.array_values << " values\n";
  }
  for (const auto& [flags, count] : totals.flags) {
    std::cout << "flags 0x" << std::hex << std::setw(4) << std::setfill('0') << flags << std::dec << ": " << count
              << " properties\n";
  }
  if (totals.files == 0 && all_ok) {
    std::cout << "no PROP files found\n";
    return 2;
  }
  std::cout << (all_ok ? "RESULT: pass\n" : "RESULT: fail\n");
  return all_ok ? 0 : 1;
}
