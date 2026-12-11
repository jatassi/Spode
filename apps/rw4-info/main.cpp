// Lists what an RW4 file holds: its textures, meshes, skeletons and animation
// lists. Given a package, lists the package's RW4 resources instead, or one of
// them if its group and instance IDs follow.
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "spode/formats/dbpf.hpp"
#include "spode/formats/format_error.hpp"
#include "spode/formats/rw4.hpp"
#include "spode/formats/rw4_objects.hpp"

using namespace spode::formats;

namespace {

std::string hex(std::uint32_t value) {
  std::ostringstream out;
  out << "0x" << std::hex << std::setw(8) << std::setfill('0') << value;
  return out.str();
}

std::string kind_name(std::uint32_t kind) {
  if (kind == kRw4KindModel) return "model";
  if (kind == kRw4KindTexture) return "texture";
  if (kind == kRw4KindSpecial) return "special";
  return hex(kind);
}

// A Direct3D 9 format: four characters, one of the two numbered formats the
// game's files use, or the number.
std::string format_name(std::uint32_t format) {
  std::string code;
  for (int i = 0; i < 4; ++i) {
    const char c = static_cast<char>(format >> (8 * i));
    if (c < '0' || c > 'Z') return format == 21 ? "A8R8G8B8" : format == 50 ? "L8" : "format " + std::to_string(format);
    code += c;
  }
  return code;
}

// D3DDECLTYPE, and RenderWare's numbers for what a vertex element is used for
// (from SporeModder FX).
std::string element_name(const Rw4VertexElement& element) {
  static const char* const kTypes[] = {"float1",  "float2",  "float3",   "float4",   "color",    "ubyte4",
                                       "short2",  "short4",  "ubyte4n",  "short2n",  "short4n",  "ushort2n",
                                       "ushort4n", "udec3",  "dec3n",    "float16_2", "float16_4"};
  static const char* const kUses[] = {"position",  nullptr,     "normal",    "color",        nullptr,        "color1",
                                      "texcoord0", "texcoord1", "texcoord2", "texcoord3",    "texcoord4",    "texcoord5",
                                      "texcoord6", "texcoord7", "blendIndices", "blendWeights", "pointSize", "position2",
                                      "normal2",   "tangent",   "binormal",  "fog",          "blendIndices2", "blendWeights2"};
  const char* const use = element.rw_usage < std::size(kUses) ? kUses[element.rw_usage] : nullptr;
  const std::string type = element.type < std::size(kTypes) ? kTypes[element.type] : "type " + std::to_string(element.type);
  return (use ? std::string(use) : "use " + std::to_string(element.rw_usage)) + " " + type;
}

// The section a reference names, which must be of the given type.
const Rw4Section& follow(const Rw4File& file, std::uint32_t reference, std::uint32_t type) {
  const auto index = rw4_referenced_section(file, reference);
  if (!index || file.sections[*index].type != type) throw FormatError("rw4: a reference names a section of the wrong type");
  return file.sections[*index];
}

void describe(const Rw4File& file) {
  std::cout << "kind: " << kind_name(file.kind) << ", sections: " << file.sections.size()
            << ", sub-references: " << file.sub_references.size() << '\n';
  const Rw4Layout layout = rw4_layout(file);
  std::ostringstream textures, meshes, skeletons, animations;
  std::size_t texture_count = 0, mesh_count = 0, skeleton_count = 0, animation_count = 0;
  for (std::size_t i = 0; i < file.sections.size(); ++i) {
    const Rw4Section& section = file.sections[i];
    if (section.type == kRw4Raster) {
      ++texture_count;
      const Rw4Raster raster = read_rw4_raster(section.data);
      textures << "  section " << i << ": " << format_name(raster.format) << ", " << raster.width << " x " << raster.height
               << ", " << int{raster.mipmap_levels} << " mipmap levels" << ((raster.flags & kRw4RasterCube) ? ", cube map" : "")
               << ", " << follow(file, raster.data, kRw4BaseResource).data.size() << " bytes\n";
    } else if (section.type == kRw4Mesh) {
      ++mesh_count;
      const Rw4Mesh mesh = read_rw4_mesh(section.data);
      const Rw4IndexBuffer indices = read_rw4_index_buffer(follow(file, mesh.index_buffer, kRw4IndexBuffer).data);
      meshes << "  section " << i << ": " << mesh.triangle_count << " triangles, " << mesh.vertex_count << " vertices, indices "
             << mesh.first_index << " to " << std::uint64_t{mesh.first_index} + mesh.index_count << " of " << indices.index_count
             << " (" << (indices.format == 101 ? "16-bit" : indices.format == 102 ? "32-bit" : "format " + std::to_string(indices.format))
             << ", " << follow(file, indices.data, kRw4BaseResource).data.size() << " bytes)\n";
      for (const std::uint32_t reference : mesh.vertex_buffers) {
        if (reference == kRw4NoReference) {
          meshes << "    no vertex buffer\n";
          continue;
        }
        const Rw4VertexBuffer buffer = read_rw4_vertex_buffer(follow(file, reference, kRw4VertexBuffer).data);
        meshes << "    vertex buffer: " << buffer.vertex_count << " vertices of " << buffer.vertex_size << " bytes ("
               << follow(file, buffer.data, kRw4BaseResource).data.size() << " bytes):";
        const char* separator = " ";
        for (const Rw4VertexElement& element : read_rw4_vertex_description(follow(file, buffer.description, kRw4VertexDescription).data).elements) {
          meshes << separator << element_name(element);
          separator = ", ";
        }
        meshes << '\n';
      }
    } else if (section.type == kRw4Skeleton) {
      ++skeleton_count;
      const Rw4Skeleton skeleton = read_rw4_skeleton(section.data, layout.section_offsets[i]);
      skeletons << "  section " << i << ": ID " << hex(skeleton.id) << ", " << skeleton.bones.size() << " bones\n";
    } else if (section.type == kRw4Animations) {
      for (const Rw4Animations::Entry& entry : read_rw4_animations(section.data).entries) {
        ++animation_count;
        const auto target = rw4_referenced_section(file, entry.animation);
        animations << "  ID " << hex(entry.id) << ": " << (target ? "section " + std::to_string(*target) : "none") << '\n';
      }
    }
  }
  std::cout << "textures: " << texture_count << '\n' << textures.str() << "meshes: " << mesh_count << '\n' << meshes.str()
            << "skeletons: " << skeleton_count << '\n' << skeletons.str() << "animations: " << animation_count << '\n' << animations.str();
}

std::uint32_t parse_id(const char* text) {
  char* end = nullptr;
  const unsigned long long value = std::strtoull(text, &end, 16);
  if (end == text || *end != '\0' || value > 0xFFFFFFFFull) throw std::runtime_error(std::string("not a 32-bit hexadecimal ID: ") + text);
  return static_cast<std::uint32_t>(value);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2 && argc != 4) {
    std::cerr << "usage: spode-rw4-info <RW4 file>\n"
                 "       spode-rw4-info <package>                     lists the package's RW4 files\n"
                 "       spode-rw4-info <package> <group> <instance>  IDs in hexadecimal\n";
    return 2;
  }
  try {
    std::ifstream in(argv[1], std::ios::binary);
    if (!in) throw std::runtime_error("cannot open the file");
    char start[4] = {};
    in.read(start, 4);
    in.clear();
    in.seekg(0);
    if (start[1] == 'R' && start[2] == 'W' && start[3] == '4') {
      if (argc != 2) throw std::runtime_error("group and instance IDs go with a package, not an RW4 file");
      const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
      describe(read_rw4(bytes));
      return 0;
    }
    const std::uint32_t group = argc == 4 ? parse_id(argv[2]) : 0, instance = argc == 4 ? parse_id(argv[3]) : 0;
    const DbpfPackage package = read_dbpf(in);
    std::size_t found = 0;
    for (const DbpfEntry& entry : package.entries) {
      if (entry.key.type != kRw4ResourceType) continue;
      if (argc == 4) {
        if (entry.key.group != group || entry.key.instance != instance) continue;
        describe(read_rw4(read_resource(in, entry)));
        return 0;
      }
      const Rw4File file = read_rw4(read_resource(in, entry));
      std::size_t textures = 0, meshes = 0;
      for (const Rw4Section& section : file.sections) {
        textures += section.type == kRw4Raster;
        meshes += section.type == kRw4Mesh;
      }
      std::cout << "group " << hex(entry.key.group) << " instance " << hex(entry.key.instance) << ": " << kind_name(file.kind)
                << ", " << meshes << " meshes, " << textures << " textures\n";
      ++found;
    }
    if (argc == 4) throw std::runtime_error("the package has no RW4 file with those IDs");
    std::cout << found << " RW4 files\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "error: " << error.what() << '\n';
    return 1;
  }
}
