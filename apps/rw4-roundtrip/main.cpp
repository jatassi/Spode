// Checks that RW4 files survive a round trip: every RW4 resource in the given
// packages is read, written back from what was read, and compared byte for byte
// with the original. Each section whose type has a reader of its own (meshes,
// textures, skeletons, animation lists) is also read and written back with
// that. Prints one line per package and a summary; a package found in a
// directory is named by its path below that directory.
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
#include "spode/formats/rw4_objects.hpp"

namespace fs = std::filesystem;
using namespace spode::formats;

namespace {

struct Totals {
  std::uint64_t packages = 0, files = 0, identical = 0, sub_references = 0;
  // Sections of the types that have a reader of their own, how many of them
  // come back identical from that reader and its writer, and the references
  // to other sections they hold.
  std::uint64_t typed = 0, typed_identical = 0, references = 0;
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

// Reads a section with its type's reader, checks that every reference it holds
// names a section, and writes it back. Returns false, leaving `rewritten`
// alone, if the type has no reader.
bool rewrite_typed(const Rw4File& file, const Rw4Section& section, std::uint32_t offset, Totals& totals,
                   std::vector<std::uint8_t>& rewritten) {
  const auto check = [&](std::uint32_t reference) {
    rw4_referenced_section(file, reference);
    ++totals.references;
  };
  switch (section.type) {
    case kRw4Raster: {
      const Rw4Raster raster = read_rw4_raster(section.data);
      check(raster.data);
      rewritten = write_rw4_raster(raster);
      return true;
    }
    case kRw4VertexDescription:
      rewritten = write_rw4_vertex_description(read_rw4_vertex_description(section.data));
      return true;
    case kRw4VertexBuffer: {
      const Rw4VertexBuffer buffer = read_rw4_vertex_buffer(section.data);
      check(buffer.description);
      check(buffer.data);
      rewritten = write_rw4_vertex_buffer(buffer);
      return true;
    }
    case kRw4IndexBuffer: {
      const Rw4IndexBuffer buffer = read_rw4_index_buffer(section.data);
      check(buffer.data);
      rewritten = write_rw4_index_buffer(buffer);
      return true;
    }
    case kRw4Mesh: {
      const Rw4Mesh mesh = read_rw4_mesh(section.data);
      check(mesh.index_buffer);
      for (const std::uint32_t buffer : mesh.vertex_buffers) check(buffer);
      rewritten = write_rw4_mesh(mesh);
      return true;
    }
    case kRw4MeshStateLink: {
      const Rw4MeshStateLink link = read_rw4_mesh_state_link(section.data);
      check(link.mesh);
      for (const std::uint32_t state : link.states) check(state);
      rewritten = write_rw4_mesh_state_link(link);
      return true;
    }
    case kRw4Skeleton:
      rewritten = write_rw4_skeleton(read_rw4_skeleton(section.data, offset), offset);
      return true;
    case kRw4Animations: {
      const Rw4Animations animations = read_rw4_animations(section.data);
      check(animations.self_reference);
      for (const Rw4Animations::Entry& entry : animations.entries) check(entry.animation);
      rewritten = write_rw4_animations(animations);
      return true;
    }
    default:
      return false;
  }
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
        const Rw4Layout layout = rw4_layout(file);
        std::vector<std::uint8_t> rewritten;
        for (std::size_t i = 0; i < file.sections.size(); ++i) {
          const Rw4Section& section = file.sections[i];
          Totals::Use& use = totals.types[section.type];
          ++use.sections;
          use.bytes += section.data.size();
          if (!rewrite_typed(file, section, layout.section_offsets[i], totals, rewritten)) continue;
          ++totals.typed;
          if (rewritten != section.data) throw std::runtime_error("a rewritten section of type " + hex(section.type) + " differs");
          ++totals.typed_identical;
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
  std::cout << "sections with a reader of their own: " << totals.typed << ", byte-identical after rewrite: "
            << totals.typed_identical << '\n'
            << "references they hold, all to sections that exist: " << totals.references << '\n';
  if (totals.files == 0 && all_ok) {
    std::cout << "no RW4 files found\n";
    return 2;
  }
  std::cout << (all_ok ? "RESULT: pass\n" : "RESULT: fail\n");
  return all_ok ? 0 : 1;
}
