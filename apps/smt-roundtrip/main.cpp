// Checks that the .smt files (shader packages, shader fragments and material
// links) survive a round trip: every one in the given packages is read,
// written back from what was read, and compared byte for byte with the
// original. With --extract, also writes each shader's bytecode to a file.
// Prints one line per package that holds .smt files and a summary; only file
// names are printed, never the directories they were found in.
//
// The bytecode is the game's, so the folder given to --extract must be
// outside this repository. Extraction never overwrites a file: start with an
// empty folder. A file that cannot be written fails the run.
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "spode/formats/dbpf.hpp"
#include "spode/formats/material_links.hpp"
#include "spode/formats/shader_fragments.hpp"
#include "spode/formats/shader_package.hpp"

namespace fs = std::filesystem;
using namespace spode::formats;
using Bytes = std::vector<std::uint8_t>;

namespace {

struct Totals {
  std::uint64_t packages = 0, files = 0, identical = 0;
  std::uint64_t shader_packages = 0, standard_shaders = 0, standard_entries = 0, builders = 0, builder_entries = 0;
  std::uint64_t vertex_shaders = 0, pixel_shaders = 0;
  std::uint64_t fragment_files = 0, vertex_fragments = 0, pixel_fragments = 0;
  std::uint64_t link_files = 0, materials = 0, textures = 0;
  std::uint64_t bytecodes = 0, bytecode_bytes = 0, extracted = 0;
  std::set<std::string> distinct;
};

std::string hex8(std::uint32_t value) {
  char text[9];
  std::snprintf(text, sizeof text, "%08x", static_cast<unsigned>(value));
  return text;
}

// Counts one shader's bytecode and, if `folder` is not empty, writes it to `folder/name`.
void take_bytecode(const Bytes& bytecode, const fs::path& folder, const std::string& name, Totals& totals) {
  if (bytecode.empty()) return;
  ++totals.bytecodes;
  totals.bytecode_bytes += bytecode.size();
  totals.distinct.emplace(bytecode.begin(), bytecode.end());
  if (folder.empty()) return;
  // Nothing is overwritten: a file already there is from an earlier run, or from another package or
  // shader whose name comes out the same, and either way the folder would not hold what this run reports.
  fs::create_directories(folder);
  if (fs::exists(folder / name)) throw std::runtime_error("the output folder already holds " + name);
  std::ofstream out(folder / name, std::ios::binary);
  out.write(reinterpret_cast<const char*>(bytecode.data()), static_cast<std::streamsize>(bytecode.size()));
  out.close();
  if (!out) throw std::runtime_error("cannot write " + name);
  ++totals.extracted;
}

// Reads one .smt file, checks that it writes back unchanged, and counts what it holds.
// `folder` is where this file's bytecode goes, or empty.
void check_file(const DbpfEntry& entry, const Bytes& original, const fs::path& folder, Totals& totals) {
  if (entry.key.group == kSmtShaderPackageGroup) {
    const ShaderPackage package = read_shader_package(original);
    if (write_shader_package(package) != original) throw std::runtime_error("the rewritten file differs");
    ++totals.shader_packages;
    totals.standard_shaders += package.standard_shaders.size();
    totals.builders += package.builders.size();
    totals.vertex_shaders += package.vertex_shaders.size();
    totals.pixel_shaders += package.pixel_shaders.size();
    for (const ShaderBuilder& builder : package.builders) totals.builder_entries += builder.entries.size();
    // A standard shader's files are named by its place in the list, its ID and the entry's index.
    for (std::size_t i = 0; i < package.standard_shaders.size(); ++i) {
      const StandardShader& shader = package.standard_shaders[i];
      totals.standard_entries += shader.entries.size();
      for (const StandardShaderEntry& e : shader.entries) {
        const std::string name = "standard-" + std::to_string(i) + "-" + hex8(shader.header.id) + "-" + std::to_string(e.index);
        take_bytecode(e.vertex_bytecode, folder, name + ".vso", totals);
        take_bytecode(e.pixel_bytecode, folder, name + ".pso", totals);
      }
    }
    for (std::size_t i = 0; i < package.vertex_shaders.size(); ++i) {
      take_bytecode(package.vertex_shaders[i].bytecode, folder, "vertex-" + std::to_string(i) + ".vso", totals);
    }
    for (std::size_t i = 0; i < package.pixel_shaders.size(); ++i) {
      take_bytecode(package.pixel_shaders[i].bytecode, folder, "pixel-" + std::to_string(i) + ".pso", totals);
    }
  } else if (entry.key.group == kSmtShaderFragmentsGroup) {
    const ShaderFragments fragments = read_shader_fragments(original);
    if (write_shader_fragments(fragments) != original) throw std::runtime_error("the rewritten file differs");
    ++totals.fragment_files;
    for (const VertexFragment& f : fragments.vertex_fragments) totals.vertex_fragments += f.flags & kFragmentDefined;
    for (const PixelFragment& f : fragments.pixel_fragments) totals.pixel_fragments += f.flags & kFragmentDefined;
  } else if (entry.key.group == kSmtMaterialLinksGroup) {
    const MaterialLinks links = read_material_links(original);
    if (write_material_links(links) != original) throw std::runtime_error("the rewritten file differs");
    ++totals.link_files;
    totals.materials += links.materials.size();
    for (const MaterialLink& material : links.materials) totals.textures += material.textures.size();
  } else {
    throw std::runtime_error("an .smt file in a group this tool does not know");
  }
}

// Returns true if every .smt resource in the package round-trips.
bool check_package(const fs::path& path, const std::string& name, const fs::path& extract_to, Totals& totals) {
  ++totals.packages;
  std::uint64_t files = 0, failed = 0;
  std::string problem;
  // One folder per package, named after the package with its directories folded in.
  std::string flat = name;
  std::replace(flat.begin(), flat.end(), '/', '_');
  try {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open the file");
    const DbpfPackage package = read_dbpf(in);
    for (const DbpfEntry& entry : package.entries) {
      if (entry.key.type != kSmtResourceType) continue;
      ++files;
      try {
        const fs::path folder = extract_to.empty() ? fs::path() : extract_to / flat / hex8(entry.key.instance);
        check_file(entry, read_resource(in, entry), folder, totals);
      } catch (const std::exception& error) {
        if (++failed == 1) {
          // A file system error's own text names the path, which must not be printed.
          const auto* file_system = dynamic_cast<const fs::filesystem_error*>(&error);
          std::ostringstream first;
          first << "first failure: group 0x" << std::hex << entry.key.group << ", instance 0x" << entry.key.instance << ", "
                << (file_system ? "the output folder: " + file_system->code().message() : std::string(error.what()));
          problem = first.str();
        }
      }
    }
  } catch (const std::exception& error) {
    problem = error.what();
  }
  totals.files += files;
  totals.identical += files - failed;
  if (files == 0 && problem.empty()) return true;
  std::cout << (problem.empty() ? "ok    " : "FAIL  ") << name << ": " << files << " .smt files";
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
  fs::path extract_to;
  int first = 1;
  if (argc >= 3 && std::string(argv[1]) == "--extract") {
    extract_to = argv[2];
    first = 3;
  }
  if (first >= argc) {
    std::cerr << "usage: spode-smt-roundtrip [--extract <folder>] <package or directory>...\n"
                 "Directories are searched for *.package files. --extract writes each shader's\n"
                 "bytecode under the folder, which must be outside this repository and must\n"
                 "not already hold the files.\n";
    return 2;
  }
  Totals totals;
  bool all_ok = true;
  try {
    for (int i = first; i < argc; ++i) {
      const fs::path root = argv[i];
      if (!fs::is_directory(root)) {
        all_ok &= check_package(root, root.filename().string(), extract_to, totals);
        continue;
      }
      std::vector<fs::path> found;
      for (const auto& item : fs::recursive_directory_iterator(root)) {
        if (item.is_regular_file() && is_package(item.path())) found.push_back(item.path());
      }
      std::sort(found.begin(), found.end());
      for (const fs::path& path : found) {
        all_ok &= check_package(path, path.lexically_relative(root).generic_string(), extract_to, totals);
      }
    }
  } catch (const fs::filesystem_error& error) {
    std::cerr << "error: " << error.code().message() << '\n';
    return 2;
  }

  std::cout << "\npackages: " << totals.packages << ", .smt files: " << totals.files
            << ", byte-identical after rewrite: " << totals.identical << '\n'
            << "shader packages: " << totals.shader_packages << ", holding " << totals.standard_shaders
            << " standard shaders with " << totals.standard_entries << " entries, " << totals.builders
            << " shader builders with " << totals.builder_entries << " entries, " << totals.vertex_shaders
            << " assembled vertex shaders and " << totals.pixel_shaders << " assembled pixel shaders\n"
            << "shader fragments files: " << totals.fragment_files << ", holding " << totals.vertex_fragments
            << " vertex fragments and " << totals.pixel_fragments << " pixel fragments in use\n"
            << "material links files: " << totals.link_files << ", holding " << totals.materials << " materials that name "
            << totals.textures << " textures\n"
            << "bytecode: " << totals.bytecodes << " shaders, " << totals.bytecode_bytes << " bytes, "
            << totals.distinct.size() << " distinct\n";
  if (!extract_to.empty()) std::cout << "extracted: " << totals.extracted << " files\n";
  if (totals.files == 0 && all_ok) {
    std::cout << "no .smt files found\n";
    return 2;
  }
  std::cout << (all_ok ? "RESULT: pass\n" : "RESULT: fail\n");
  return all_ok ? 0 : 1;
}
