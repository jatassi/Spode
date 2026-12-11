// Checks that RW4 files survive a round trip: every RW4 resource in the given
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
#include <vector>

#include "spode/formats/dbpf.hpp"
#include "spode/formats/rw4.hpp"

namespace fs = std::filesystem;
using namespace spode::formats;

namespace {

struct Totals {
  std::uint64_t packages = 0, files = 0, identical = 0, sub_references = 0;
  std::map<std::uint32_t, std::uint64_t> kinds;
  // Sections and their bytes, by section type.
  struct Use {
    std::uint64_t sections = 0, bytes = 0;
  };
  std::map<std::uint32_t, Use> types;
};

std::string hex(std::uint32_t value) {
  std::ostringstream out;
  out << "0x" << std::hex << std::setw(8) << std::setfill('0') << value;
  return out.str();
}

// Returns true if every RW4 resource in the package round-trips.
bool check_package(const fs::path& path, const std::string& name, Totals& totals) {
  ++totals.packages;
  std::uint64_t files = 0, failed = 0;
  std::string problem;
  try {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open the file");
    const DbpfPackage package = read_dbpf(in);
    for (const DbpfEntry& entry : package.entries) {
      if (entry.key.type != kRw4ResourceType) continue;
      ++files;
      try {
        const std::vector<std::uint8_t> original = read_resource(in, entry);
        const Rw4File file = read_rw4(original);
        if (write_rw4(file) != original) throw std::runtime_error("the rewritten file differs");
        ++totals.kinds[file.kind];
        totals.sub_references += file.sub_references.size();
        for (const Rw4Section& section : file.sections) {
          Totals::Use& use = totals.types[section.type];
          ++use.sections;
          use.bytes += section.data.size();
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
  std::cout << (problem.empty() ? "ok    " : "FAIL  ") << name << ": " << files << " RW4 files";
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
    std::cerr << "usage: spode-rw4-roundtrip <package or directory>...\n"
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

  std::cout << "\npackages: " << totals.packages << ", RW4 files: " << totals.files
            << ", byte-identical after rewrite: " << totals.identical << '\n';
  for (const auto& [kind, count] : totals.kinds) std::cout << "kind " << hex(kind) << ": " << count << " files\n";
  for (const auto& [type, use] : totals.types) {
    std::cout << "section type " << hex(type) << ": " << use.sections << " sections, " << use.bytes << " bytes\n";
  }
  std::cout << "sub-references: " << totals.sub_references << '\n';
  if (totals.files == 0 && all_ok) {
    std::cout << "no RW4 files found\n";
    return 2;
  }
  std::cout << (all_ok ? "RESULT: pass\n" : "RESULT: fail\n");
  return all_ok ? 0 : 1;
}
