#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "spode/formats/rw4.hpp"

namespace spode::formats {

// Readers and writers for the RW4 sections that describe meshes, textures,
// skeletons and lists of animations. Each reader takes a section's bytes and
// each writer gives them back unchanged. The layouts follow SporeModder FX
// (GPL-3.0); the names of fields it does not explain start with "unknown".
// Readers throw FormatError if a section's size does not fit its type.
//
// Several sections hold a field that the game overwrites with an address once
// the file is loaded. The game's files hold leftover addresses there, so the
// fields are kept as read; their names start with "runtime".

inline constexpr std::uint32_t kRw4Raster = 0x00020003;
inline constexpr std::uint32_t kRw4VertexDescription = 0x00020004;
inline constexpr std::uint32_t kRw4VertexBuffer = 0x00020005;
inline constexpr std::uint32_t kRw4IndexBuffer = 0x00020007;
inline constexpr std::uint32_t kRw4Mesh = 0x00020009;
inline constexpr std::uint32_t kRw4MeshStateLink = 0x0002001A;
inline constexpr std::uint32_t kRw4Skeleton = 0x00070002;
inline constexpr std::uint32_t kRw4Animations = 0x00FF0001;

// A reference from one section to another is a 32-bit value: a section's
// index, kRw4NoReference, or 0x00800000 plus an index into the file's
// sub-references.
inline constexpr std::uint32_t kRw4NoReference = 0x00400000;

// Returns the index of the section a reference names (for a sub-reference,
// the section it points into), or nothing for kRw4NoReference. Throws
// FormatError if the reference names nothing in the file.
std::optional<std::size_t> rw4_referenced_section(const Rw4File& file, std::uint32_t reference);

// A texture's description. Its pixels, every mipmap level after the other,
// are in the buffer section that `data` refers to.
struct Rw4Raster {
  // A Direct3D 9 format: a number such as 21 (A8R8G8B8), or four characters
  // such as "DXT5" read as a little-endian integer.
  std::uint32_t format = 0;
  std::uint16_t flags = 8;  // kRw4RasterCube is set for a cube map
  std::uint16_t volume_depth = 0;
  std::uint32_t runtime_texture = 0;
  std::uint16_t width = 0;
  std::uint16_t height = 0;
  std::uint8_t unknown_10 = 8;  // 4, 8 or 32 in the game's files
  std::uint8_t mipmap_levels = 0;
  std::uint16_t unknown_12 = 0;
  std::uint32_t unknown_14 = 0;
  std::uint32_t unknown_18 = 0;
  std::uint32_t data = kRw4NoReference;
  bool operator==(const Rw4Raster&) const = default;
};
inline constexpr std::uint16_t kRw4RasterCube = 0x1000;
Rw4Raster read_rw4_raster(std::span<const std::uint8_t> section);
std::vector<std::uint8_t> write_rw4_raster(const Rw4Raster& raster);

// One field of a vertex, as Direct3D 9 declares it (D3DVERTEXELEMENT9), plus
// RenderWare's own number for what the field is used for.
struct Rw4VertexElement {
  std::uint16_t stream = 0;
  std::uint16_t offset = 0;  // bytes from the start of the vertex
  std::uint8_t type = 0;     // D3DDECLTYPE
  std::uint8_t method = 0;   // D3DDECLMETHOD
  std::uint8_t usage = 0;    // D3DDECLUSAGE
  std::uint8_t usage_index = 0;
  std::uint32_t rw_usage = 0;
  bool operator==(const Rw4VertexElement&) const = default;
};

struct Rw4VertexDescription {
  std::uint32_t unknown_00 = 0;
  std::uint32_t unknown_04 = 0;
  std::uint32_t runtime_declaration = 0;
  std::uint8_t unknown_0e = 0;
  std::uint8_t vertex_size = 0;  // bytes in one vertex
  std::uint32_t element_flags = 0;
  std::uint32_t unknown_14 = 0;
  std::vector<Rw4VertexElement> elements;
  bool operator==(const Rw4VertexDescription&) const = default;
};
Rw4VertexDescription read_rw4_vertex_description(std::span<const std::uint8_t> section);
std::vector<std::uint8_t> write_rw4_vertex_description(const Rw4VertexDescription& description);

struct Rw4VertexBuffer {
  std::uint32_t description = kRw4NoReference;  // an Rw4VertexDescription
  std::uint32_t runtime_buffer = 0;
  std::uint32_t base_vertex = 0;
  std::uint32_t vertex_count = 0;
  std::uint32_t unknown_10 = 8;
  std::uint32_t vertex_size = 0;
  std::uint32_t data = kRw4NoReference;  // a buffer of vertex_count * vertex_size bytes
  bool operator==(const Rw4VertexBuffer&) const = default;
};
Rw4VertexBuffer read_rw4_vertex_buffer(std::span<const std::uint8_t> section);
std::vector<std::uint8_t> write_rw4_vertex_buffer(const Rw4VertexBuffer& buffer);

struct Rw4IndexBuffer {
  std::uint32_t runtime_buffer = 0;
  std::uint32_t start_index = 0;
  std::uint32_t index_count = 0;
  std::uint32_t usage = 8;             // D3DUSAGE; 8 is write-only
  std::uint32_t format = 101;          // D3DFORMAT: 101 for 16-bit indices, 102 for 32-bit
  std::uint32_t primitive_type = 4;    // D3DPRIMITIVETYPE; 4 is a triangle list
  std::uint32_t data = kRw4NoReference;  // a buffer of index_count indices
  bool operator==(const Rw4IndexBuffer&) const = default;
};
Rw4IndexBuffer read_rw4_index_buffer(std::span<const std::uint8_t> section);
std::vector<std::uint8_t> write_rw4_index_buffer(const Rw4IndexBuffer& buffer);

// One draw: a range of an index buffer, over a range of vertex buffers.
struct Rw4Mesh {
  std::uint32_t unknown_00 = 40;
  std::uint32_t primitive_type = 4;  // D3DPRIMITIVETYPE; 4 is a triangle list
  std::uint32_t index_buffer = kRw4NoReference;
  std::uint32_t triangle_count = 0;
  std::uint32_t first_index = 0;
  std::uint32_t index_count = 0;
  std::uint32_t first_vertex = 0;
  std::uint32_t vertex_count = 0;
  // References to Rw4VertexBuffer sections. A mesh whose vertices come from
  // blend shapes holds kRw4NoReference here.
  std::vector<std::uint32_t> vertex_buffers;
  bool operator==(const Rw4Mesh&) const = default;
};
Rw4Mesh read_rw4_mesh(std::span<const std::uint8_t> section);
std::vector<std::uint8_t> write_rw4_mesh(const Rw4Mesh& mesh);

// Ties a mesh to the compiled render states (materials) it is drawn with.
struct Rw4MeshStateLink {
  std::uint32_t mesh = kRw4NoReference;
  std::vector<std::uint32_t> states;  // references to sections of type 0x2000B
  bool operator==(const Rw4MeshStateLink&) const = default;
};
Rw4MeshStateLink read_rw4_mesh_state_link(std::span<const std::uint8_t> section);
std::vector<std::uint8_t> write_rw4_mesh_state_link(const Rw4MeshStateLink& link);

struct Rw4Bone {
  std::uint32_t name = 0;  // a name hash
  std::uint32_t flags = 0;
  std::int32_t parent = -1;  // index into the skeleton's bones, or -1
  bool operator==(const Rw4Bone&) const = default;
};

struct Rw4Skeleton {
  std::uint32_t id = 0;
  std::vector<Rw4Bone> bones;
  bool operator==(const Rw4Skeleton&) const = default;
};
// A skeleton holds offsets from the start of the file to its own arrays, so
// reading and writing one need the section's offset, from rw4_layout(). The
// reader throws FormatError if the arrays are not where the writer puts them.
Rw4Skeleton read_rw4_skeleton(std::span<const std::uint8_t> section, std::uint32_t section_offset);
std::vector<std::uint8_t> write_rw4_skeleton(const Rw4Skeleton& skeleton, std::uint32_t section_offset);

// A list of animations by ID. The game's files do not always sort it.
struct Rw4Animations {
  struct Entry {
    std::uint32_t id = 0;
    std::uint32_t animation = kRw4NoReference;  // a section of type 0x70001
    bool operator==(const Entry&) const = default;
  };
  // A sub-reference to this section, 8 bytes in, in every file of the game.
  std::uint32_t self_reference = kRw4NoReference;
  std::vector<Entry> entries;
  bool operator==(const Rw4Animations&) const = default;
};
Rw4Animations read_rw4_animations(std::span<const std::uint8_t> section);
std::vector<std::uint8_t> write_rw4_animations(const Rw4Animations& animations);

}  // namespace spode::formats
