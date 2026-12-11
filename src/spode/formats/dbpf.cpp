#include "spode/formats/dbpf.hpp"

#include <algorithm>
#include <istream>
#include <limits>
#include <ostream>
#include <span>
#include <stdexcept>
#include <string>

#include "spode/formats/format_error.hpp"
#include "spode/formats/refpack.hpp"

namespace spode::formats {
namespace {

constexpr std::uint32_t kMagicDbpf = 0x46504244;  // "DBPF"
constexpr std::uint32_t kMagicDbbf = 0x46424244;  // "DBBF"
constexpr std::uint32_t kKnownIndexFlags = kDbpfSharedType | kDbpfSharedGroup | kDbpfSharedExtra;
constexpr std::uint32_t kStoredSizeFlag = 0x80000000u;

// Header field positions. The index size and offset are 32-bit in DBPF and 64-bit in DBBF.
constexpr std::size_t kMajorAt = 4, kMinorAt = 8, kIndexMajorAt = 32, kIndexCountAt = 36;
constexpr std::size_t kDbpfIndexSizeAt = 44, kDbpfIndexMinorAt = 60, kDbpfIndexOffsetAt = 64;
constexpr std::size_t kDbbfIndexSizeAt = 40, kDbbfIndexMinorAt = 52, kDbbfIndexOffsetAt = 56;

std::uint64_t get(std::span<const std::uint8_t> bytes, std::size_t at, std::size_t width) {
  std::uint64_t value = 0;
  for (std::size_t i = 0; i < width; ++i) value |= std::uint64_t{bytes[at + i]} << (8 * i);
  return value;
}

void put(std::span<std::uint8_t> bytes, std::size_t at, std::size_t width, std::uint64_t value) {
  for (std::size_t i = 0; i < width; ++i) bytes[at + i] = static_cast<std::uint8_t>(value >> (8 * i));
}

void append(std::vector<std::uint8_t>& bytes, std::size_t width, std::uint64_t value) {
  bytes.resize(bytes.size() + width);
  put(bytes, bytes.size() - width, width, value);
}

std::uint64_t stream_size(std::istream& in) {
  in.clear();
  in.seekg(0, std::ios::end);
  const auto end = in.tellg();
  if (end < 0) throw FormatError("dbpf: cannot find the size of the file");
  return static_cast<std::uint64_t>(end);
}

std::vector<std::uint8_t> read_at(std::istream& in, std::uint64_t offset, std::uint64_t size, const char* what) {
  const std::uint64_t total = stream_size(in);
  if (offset > total || size > total - offset) throw FormatError(std::string("dbpf: ") + what + " lies outside the file");
  std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
  in.seekg(static_cast<std::streamoff>(offset));
  in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size));
  if (!in) throw FormatError(std::string("dbpf: cannot read ") + what);
  return bytes;
}

std::size_t record_size(bool wide, std::uint32_t flags) {
  std::size_t size = (wide ? 8 : 4) + 4 + 4 + 4 + 2 + 1 + 1;  // offset, instance, sizes, compression, saved, padding
  for (const std::uint32_t bit : {kDbpfSharedType, kDbpfSharedGroup, kDbpfSharedExtra}) {
    if (!(flags & bit)) size += 4;
  }
  return size;
}

}  // namespace

DbpfPackage read_dbpf(std::istream& in) {
  DbpfPackage package;
  if (stream_size(in) < kDbpfHeaderSize) throw FormatError("dbpf: the file is too short for a header");
  package.raw_header = read_at(in, 0, kDbpfHeaderSize, "the header");
  const std::uint64_t magic = get(package.raw_header, 0, 4);
  if (magic != kMagicDbpf && magic != kMagicDbbf) throw FormatError("dbpf: not a DBPF or DBBF file");
  package.wide = magic == kMagicDbbf;
  if (package.wide) package.raw_header = read_at(in, 0, kDbbfHeaderSize, "the header");
  const std::span<const std::uint8_t> header = package.raw_header;
  package.major_version = static_cast<std::uint32_t>(get(header, kMajorAt, 4));
  package.minor_version = static_cast<std::uint32_t>(get(header, kMinorAt, 4));
  package.index_major_version = static_cast<std::uint32_t>(get(header, kIndexMajorAt, 4));
  const std::uint64_t count = get(header, kIndexCountAt, 4);
  if (package.wide) {
    package.index_size = get(header, kDbbfIndexSizeAt, 8);
    package.index_minor_version = static_cast<std::uint32_t>(get(header, kDbbfIndexMinorAt, 4));
    package.index_offset = get(header, kDbbfIndexOffsetAt, 8);
  } else {
    package.index_size = get(header, kDbpfIndexSizeAt, 4);
    package.index_minor_version = static_cast<std::uint32_t>(get(header, kDbpfIndexMinorAt, 4));
    package.index_offset = get(header, kDbpfIndexOffsetAt, 4);
  }
  // Other index versions lay their records out differently.
  if (package.index_minor_version != 3) throw FormatError("dbpf: unsupported index version");

  const std::vector<std::uint8_t> index = read_at(in, package.index_offset, package.index_size, "the index");
  std::size_t pos = 0;
  const auto take = [&](std::size_t width) {
    if (index.size() - pos < width) throw FormatError("dbpf: the index is shorter than its entries");
    pos += width;
    return get(index, pos - width, width);
  };
  const auto take32 = [&] { return static_cast<std::uint32_t>(take(4)); };
  package.index_flags = take32();
  if (package.index_flags & ~kKnownIndexFlags) throw FormatError("dbpf: unknown index flags");
  const bool shared_type = package.index_flags & kDbpfSharedType;
  const bool shared_group = package.index_flags & kDbpfSharedGroup;
  const bool shared_extra = package.index_flags & kDbpfSharedExtra;
  if (shared_type) package.shared_type = take32();
  if (shared_group) package.shared_group = take32();
  if (shared_extra) package.shared_extra = take32();
  if ((index.size() - pos) / record_size(package.wide, package.index_flags) < count) {
    throw FormatError("dbpf: the index is shorter than its entries");
  }
  package.entries.reserve(static_cast<std::size_t>(count));
  for (std::uint64_t i = 0; i < count; ++i) {
    DbpfEntry entry;
    entry.key.type = shared_type ? package.shared_type : take32();
    entry.key.group = shared_group ? package.shared_group : take32();
    entry.extra = shared_extra ? package.shared_extra : take32();
    entry.key.instance = take32();
    entry.offset = take(package.wide ? 8 : 4);
    const std::uint32_t size_field = take32();
    entry.stored_size = size_field & ~kStoredSizeFlag;
    entry.stored_size_flag = size_field & kStoredSizeFlag;
    entry.memory_size = take32();
    entry.compression = static_cast<std::uint16_t>(take(2));
    entry.saved = static_cast<std::uint8_t>(take(1));
    entry.padding = static_cast<std::uint8_t>(take(1));
    package.entries.push_back(entry);
  }
  if (pos != index.size()) throw FormatError("dbpf: the index is longer than its entries");
  return package;
}

std::vector<std::uint8_t> read_stored(std::istream& in, const DbpfEntry& entry) {
  return read_at(in, entry.offset, entry.stored_size, "a resource");
}

std::vector<std::uint8_t> read_resource(std::istream& in, const DbpfEntry& entry) {
  std::vector<std::uint8_t> stored = read_stored(in, entry);
  if (entry.compression == kDbpfStoredRaw) return stored;
  if (entry.compression != kDbpfStoredRefPack) throw FormatError("dbpf: unknown compression type");
  std::vector<std::uint8_t> data = refpack_decompress(stored);
  if (data.size() != entry.memory_size) throw FormatError("dbpf: a resource does not have the size its entry gives");
  return data;
}

void write_dbpf(std::ostream& out, DbpfPackage& package,
                const std::function<std::vector<std::uint8_t>(std::size_t)>& stored) {
  std::uint64_t position = package.wide ? kDbbfHeaderSize : kDbpfHeaderSize;
  for (DbpfEntry& entry : package.entries) {
    entry.offset = position;
    position += entry.stored_size;
  }
  package.index_offset = position;
  write_dbpf_in_place(out, package, stored, {});
}

void write_dbpf_in_place(std::ostream& out, DbpfPackage& package,
                         const std::function<std::vector<std::uint8_t>(std::size_t)>& stored,
                         const std::function<std::vector<std::uint8_t>(std::uint64_t, std::uint64_t)>& unused) {
  if (package.index_flags & ~kKnownIndexFlags) throw std::invalid_argument("dbpf: unknown index flags");
  if (package.entries.size() > std::numeric_limits<std::uint32_t>::max()) {
    throw std::invalid_argument("dbpf: too many entries");
  }
  const std::size_t header_size = package.wide ? kDbbfHeaderSize : kDbpfHeaderSize;
  const std::size_t offset_width = package.wide ? 8 : 4;
  const std::uint64_t max_offset = package.wide ? std::numeric_limits<std::uint64_t>::max()
                                                : std::numeric_limits<std::uint32_t>::max();
  const bool shared_type = package.index_flags & kDbpfSharedType;
  const bool shared_group = package.index_flags & kDbpfSharedGroup;
  const bool shared_extra = package.index_flags & kDbpfSharedExtra;

  std::vector<std::uint8_t> index;
  append(index, 4, package.index_flags);
  if (shared_type) append(index, 4, package.shared_type);
  if (shared_group) append(index, 4, package.shared_group);
  if (shared_extra) append(index, 4, package.shared_extra);
  for (const DbpfEntry& entry : package.entries) {
    if ((shared_type && entry.key.type != package.shared_type) ||
        (shared_group && entry.key.group != package.shared_group) ||
        (shared_extra && entry.extra != package.shared_extra)) {
      throw std::invalid_argument("dbpf: an entry differs from an ID the index shares");
    }
    if (entry.stored_size & kStoredSizeFlag) throw std::invalid_argument("dbpf: a resource is too large");
    if (entry.offset > max_offset) throw std::invalid_argument("dbpf: the package is too large for 32-bit offsets");
    if (!shared_type) append(index, 4, entry.key.type);
    if (!shared_group) append(index, 4, entry.key.group);
    if (!shared_extra) append(index, 4, entry.extra);
    append(index, 4, entry.key.instance);
    append(index, offset_width, entry.offset);
    append(index, 4, entry.stored_size | (entry.stored_size_flag ? kStoredSizeFlag : 0));
    append(index, 4, entry.memory_size);
    append(index, 2, entry.compression);
    append(index, 1, entry.saved);
    append(index, 1, entry.padding);
  }
  if (package.index_offset > max_offset) throw std::invalid_argument("dbpf: the package is too large for 32-bit offsets");
  package.index_size = index.size();

  std::vector<std::uint8_t> header = package.raw_header;
  header.resize(header_size, 0);
  put(header, 0, 4, package.wide ? kMagicDbbf : kMagicDbpf);
  put(header, kMajorAt, 4, package.major_version);
  put(header, kMinorAt, 4, package.minor_version);
  put(header, kIndexMajorAt, 4, package.index_major_version);
  put(header, kIndexCountAt, 4, package.entries.size());
  put(header, package.wide ? kDbbfIndexSizeAt : kDbpfIndexSizeAt, offset_width, package.index_size);
  put(header, package.wide ? kDbbfIndexMinorAt : kDbpfIndexMinorAt, 4, package.index_minor_version);
  put(header, package.wide ? kDbbfIndexOffsetAt : kDbpfIndexOffsetAt, offset_width, package.index_offset);

  // The parts of the file in the order they are written. The index is part entries.size().
  const std::size_t index_part = package.entries.size();
  const auto offset_of = [&](std::size_t part) {
    return part == index_part ? package.index_offset : package.entries[part].offset;
  };
  const auto size_of = [&](std::size_t part) {
    return part == index_part ? std::uint64_t{index.size()} : std::uint64_t{package.entries[part].stored_size};
  };
  std::vector<std::size_t> parts(package.entries.size() + 1);
  for (std::size_t i = 0; i < parts.size(); ++i) parts[i] = i;
  std::stable_sort(parts.begin(), parts.end(), [&](std::size_t a, std::size_t b) {
    return offset_of(a) != offset_of(b) ? offset_of(a) < offset_of(b) : size_of(a) < size_of(b);
  });
  std::uint64_t position = header_size;
  for (const std::size_t part : parts) {
    if (offset_of(part) < position) throw std::invalid_argument("dbpf: parts of the package overlap");
    if (offset_of(part) > position && !unused) throw std::invalid_argument("dbpf: the package has unused space");
    position = offset_of(part) + size_of(part);
  }

  const auto write = [&](const std::vector<std::uint8_t>& bytes, std::uint64_t expected_size) {
    if (bytes.size() != expected_size) throw std::invalid_argument("dbpf: supplied bytes do not have the size asked for");
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  };
  write(header, header_size);
  position = header_size;
  for (const std::size_t part : parts) {
    if (offset_of(part) > position) write(unused(position, offset_of(part) - position), offset_of(part) - position);
    write(part == index_part ? index : stored(part), size_of(part));
    position = offset_of(part) + size_of(part);
  }
  if (!out) throw std::ios_base::failure("dbpf: writing the package failed");
}

}  // namespace spode::formats
