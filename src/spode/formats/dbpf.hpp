#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <iosfwd>
#include <vector>

namespace spode::formats {

// DBPF is the package format that holds Spore's resources: a header, the
// resources' bytes, and an index that names each resource by three 32-bit IDs.
// A "DBBF" package is the same with 64-bit offsets. Integers are little-endian.

struct ResourceKey {
  std::uint32_t type = 0;
  std::uint32_t group = 0;
  std::uint32_t instance = 0;
  bool operator==(const ResourceKey&) const = default;
};

inline constexpr std::uint16_t kDbpfStoredRaw = 0x0000;
inline constexpr std::uint16_t kDbpfStoredRefPack = 0xFFFF;

// One index record. The reader keeps every field as found, so that writing a
// package back reproduces its index exactly.
struct DbpfEntry {
  ResourceKey key;
  // A third ID field whose meaning is unknown. SporeModder FX only handles
  // indexes that share it (kDbpfSharedExtra) and never reads it from a record.
  // Its place in a record, between group and instance, follows published
  // notes on the related Sims 3 package format and is unconfirmed for Spore.
  std::uint32_t extra = 0;
  // Where the resource's bytes start in the file. write_dbpf() sets it.
  std::uint64_t offset = 0;
  // The number of bytes in the file, and the top bit of the field that holds it.
  std::uint32_t stored_size = 0;
  bool stored_size_flag = true;
  // The size of the resource once decompressed.
  std::uint32_t memory_size = 0;
  // kDbpfStoredRaw or kDbpfStoredRefPack.
  std::uint16_t compression = kDbpfStoredRaw;
  std::uint8_t saved = 1;
  std::uint8_t padding = 0;
  bool operator==(const DbpfEntry&) const = default;
};

// Index flag bits: when set, every entry shares one value for that field, and
// the value is stored once in the index instead of in each record.
inline constexpr std::uint32_t kDbpfSharedType = 1u << 0;
inline constexpr std::uint32_t kDbpfSharedGroup = 1u << 1;
inline constexpr std::uint32_t kDbpfSharedExtra = 1u << 2;

struct DbpfPackage {
  bool wide = false;  // true for "DBBF"
  std::uint32_t major_version = 3;
  std::uint32_t minor_version = 0;
  std::uint32_t index_major_version = 0;
  std::uint32_t index_minor_version = 3;
  // Set by read_dbpf() and write_dbpf().
  std::uint64_t index_offset = 0;
  std::uint64_t index_size = 0;
  // The header as read, to carry the bytes whose meaning is unknown. Empty for
  // a new package, which gets zeros there. The fields above override it.
  std::vector<std::uint8_t> raw_header;

  std::uint32_t index_flags = kDbpfSharedExtra;
  std::uint32_t shared_type = 0;
  std::uint32_t shared_group = 0;
  std::uint32_t shared_extra = 0;
  std::vector<DbpfEntry> entries;
};

inline constexpr std::size_t kDbpfHeaderSize = 96;
inline constexpr std::size_t kDbbfHeaderSize = 120;

// Reads a package's header and index. Throws FormatError if they are malformed.
DbpfPackage read_dbpf(std::istream& in);

// Returns an entry's bytes as they are in the file.
std::vector<std::uint8_t> read_stored(std::istream& in, const DbpfEntry& entry);

// Returns an entry's resource, decompressed if it is stored compressed.
std::vector<std::uint8_t> read_resource(std::istream& in, const DbpfEntry& entry);

// Writes a package: the header, each entry's stored bytes in index order, then
// the index. `stored(i)` supplies the bytes of entry i as they go in the file,
// and must return entries[i].stored_size bytes. Sets the entries' offsets and
// the package's index offset and size. Throws std::invalid_argument if the
// package cannot be represented, such as an entry that differs from a shared
// ID; if `stored` returns the wrong number of bytes, part of the package has
// already been written by then.
void write_dbpf(std::ostream& out, DbpfPackage& package,
                const std::function<std::vector<std::uint8_t>(std::size_t)>& stored);

// Writes a package with every resource at its entry's offset and the index at
// the package's index offset, which is how to reproduce a package as it was
// read. The game's packages keep resources in an order of their own and hold
// stretches that no entry refers to; `unused(offset, size)` supplies the bytes
// for each such stretch, and may be empty for a package that has none. Sets
// the package's index size. Throws std::invalid_argument as write_dbpf() does,
// and also if resources or the index overlap each other or the header.
void write_dbpf_in_place(std::ostream& out, DbpfPackage& package,
                         const std::function<std::vector<std::uint8_t>(std::size_t)>& stored,
                         const std::function<std::vector<std::uint8_t>(std::uint64_t, std::uint64_t)>& unused);

}  // namespace spode::formats
