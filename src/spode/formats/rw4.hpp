#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace spode::formats {

// RW4 is the RenderWare 4 file that holds Spore's models, textures, skeletons
// and animations. A file is a header, a list of sections, and a table that
// gives each section's type, size and alignment. Integers are little-endian.
// The layout follows SporeModder FX (GPL-3.0) and was checked against every
// RW4 file in the game.

// The type ID of RW4 resources in a package.
inline constexpr std::uint32_t kRw4ResourceType = 0x2F4E681B;

// What a file holds, from its header.
inline constexpr std::uint32_t kRw4KindModel = 0x00000001;
inline constexpr std::uint32_t kRw4KindTexture = 0x04000000;
inline constexpr std::uint32_t kRw4KindSpecial = 0xCAFED00D;

// The section type for raw buffers: vertices, indices and texture pixels. The
// file keeps these sections together after all the others.
inline constexpr std::uint32_t kRw4BaseResource = 0x00010030;

struct Rw4Section {
  std::uint32_t type = 0;
  // The section starts at a multiple of this many bytes. A power of two.
  std::uint32_t alignment = 4;
  std::vector<std::uint8_t> data;
  bool operator==(const Rw4Section&) const = default;
};

// Names a place inside a section, so that other sections can refer to it.
struct Rw4SubReference {
  std::uint32_t section = 0;  // index into Rw4File::sections
  std::uint32_t offset = 0;   // bytes from the section's start
  bool operator==(const Rw4SubReference&) const = default;
};

struct Rw4File {
  std::uint32_t kind = kRw4KindModel;
  // The header word at 0x64, whose meaning is unknown. SporeModder FX writes
  // 0x00C00758 in every file; the game's files hold 70 different values.
  std::uint32_t unknown_64 = 0;
  // The section types the header declares, after five that every file has. A
  // section's type must be listed here unless it is kRw4BaseResource. Most of
  // the game's files list the types they use in rising order, but some list
  // types they do not use, so the list is kept as read.
  std::vector<std::uint32_t> types;
  std::vector<Rw4Section> sections;
  std::vector<Rw4SubReference> sub_references;
  bool operator==(const Rw4File&) const = default;
};

// Where write_rw4() puts things. Some sections hold offsets from the start of
// the file to places inside themselves, so code that builds or reads such a
// section needs to know where the section starts.
struct Rw4Layout {
  // Each section's offset from the start of the file.
  std::vector<std::uint32_t> section_offsets;
  std::uint32_t table_offset = 0;           // the section table
  std::uint32_t sub_references_offset = 0;  // after the section table
  std::uint32_t buffers_offset = 0;         // where kRw4BaseResource sections start
  std::uint32_t file_size = 0;
};

// Throws std::invalid_argument if the file cannot be written: a section type
// that is not listed, an alignment that is not a power of two, or more than
// 4 GB.
Rw4Layout rw4_layout(const Rw4File& file);

// Reads a file. Throws FormatError if it is malformed, or if it is laid out
// in a way that write_rw4() would not reproduce byte for byte.
Rw4File read_rw4(std::span<const std::uint8_t> bytes);

// Writes a file. Throws std::invalid_argument as rw4_layout() does.
std::vector<std::uint8_t> write_rw4(const Rw4File& file);

}  // namespace spode::formats
