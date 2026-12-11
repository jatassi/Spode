#include "spode/formats/dbpf.hpp"

#include <cstdint>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "check.hpp"
#include "spode/formats/format_error.hpp"
#include "spode/formats/refpack.hpp"

using namespace spode::formats;
using Bytes = std::vector<std::uint8_t>;

namespace {

Bytes text(std::string_view s) { return Bytes(s.begin(), s.end()); }

Bytes write(DbpfPackage& package, const std::vector<Bytes>& stored) {
  std::ostringstream out;
  write_dbpf(out, package, [&](std::size_t i) { return stored.at(i); });
  const std::string s = out.str();
  return Bytes(s.begin(), s.end());
}

std::istringstream stream(const Bytes& bytes) { return std::istringstream(std::string(bytes.begin(), bytes.end())); }

DbpfPackage read(const Bytes& bytes) {
  auto in = stream(bytes);
  return read_dbpf(in);
}

std::uint32_t u32(const Bytes& bytes, std::size_t at) {
  return bytes[at] | bytes[at + 1] << 8 | bytes[at + 2] << 16 | std::uint32_t{bytes[at + 3]} << 24;
}

void set32(Bytes& bytes, std::size_t at, std::uint32_t value) {
  for (int i = 0; i < 4; ++i) bytes[at + i] = static_cast<std::uint8_t>(value >> (8 * i));
}

DbpfEntry entry(ResourceKey key, const Bytes& stored, std::uint32_t memory_size, std::uint16_t compression) {
  DbpfEntry e;
  e.key = key;
  e.stored_size = static_cast<std::uint32_t>(stored.size());
  e.memory_size = memory_size;
  e.compression = compression;
  return e;
}

// Two resources, the second compressed.
struct Sample {
  Bytes hello = text("hello"), plain = Bytes(300, std::uint8_t{'z'}), packed = refpack_compress(plain);
  std::vector<Bytes> stored = {hello, packed};
  DbpfPackage package;
  Sample() {
    package.entries = {entry({0x11, 0x22, 0x33}, hello, 5, kDbpfStoredRaw),
                       entry({0x44, 0x55, 0x66}, packed, 300, kDbpfStoredRefPack)};
  }
};

// Checks every byte of a small package against the layout.
void test_layout() {
  Sample s;
  const Bytes file = write(s.package, s.stored);
  const std::size_t data = s.hello.size() + s.packed.size();
  CHECK(file.size() == 96 + data + 8 + 2 * 28);
  CHECK(Bytes(file.begin(), file.begin() + 4) == text("DBPF"));
  CHECK(u32(file, 4) == 3);    // major version
  CHECK(u32(file, 8) == 0);    // minor version
  CHECK(u32(file, 32) == 0);   // index major version
  CHECK(u32(file, 36) == 2);   // entry count
  CHECK(u32(file, 44) == 64);  // index size
  CHECK(u32(file, 60) == 3);   // index minor version
  CHECK(u32(file, 64) == 96 + data);  // index offset
  for (const std::size_t at : {12u, 16u, 20u, 24u, 28u, 40u, 48u, 52u, 56u, 68u, 72u, 76u, 80u, 84u, 88u, 92u}) {
    CHECK(u32(file, at) == 0);
  }
  CHECK(Bytes(file.begin() + 96, file.begin() + 101) == s.hello);
  CHECK(Bytes(file.begin() + 101, file.begin() + 96 + data) == s.packed);
  std::size_t at = 96 + data;
  CHECK(u32(file, at) == kDbpfSharedExtra);
  CHECK(u32(file, at + 4) == 0);  // the shared extra ID
  at += 8;
  CHECK(u32(file, at) == 0x11 && u32(file, at + 4) == 0x22 && u32(file, at + 8) == 0x33);
  CHECK(u32(file, at + 12) == 96);                 // offset
  CHECK(u32(file, at + 16) == (0x80000000u | 5));  // stored size and its flag
  CHECK(u32(file, at + 20) == 5);                  // memory size
  CHECK(u32(file, at + 24) == 0x00010000u);        // not compressed, saved, padding
  at += 28;
  CHECK(u32(file, at) == 0x44 && u32(file, at + 4) == 0x55 && u32(file, at + 8) == 0x66);
  CHECK(u32(file, at + 12) == 101);
  CHECK(u32(file, at + 16) == (0x80000000u | s.packed.size()));
  CHECK(u32(file, at + 20) == 300);
  CHECK(u32(file, at + 24) == 0x0001FFFFu);
  CHECK(s.package.index_offset == 96 + data && s.package.index_size == 64);
  CHECK(s.package.entries[1].offset == 101);
}

std::uint64_t u64(const Bytes& bytes, std::size_t at) { return u32(bytes, at) | std::uint64_t{u32(bytes, at + 4)} << 32; }

// Checks the bytes of the DBBF header and of indexes with other flags.
void test_layout_variants() {
  // DBBF, sharing only the type: records hold group, extra, instance and an 8-byte offset.
  Sample wide;
  wide.package.wide = true;
  wide.package.index_major_version = 7;
  wide.package.index_flags = kDbpfSharedType;
  wide.package.shared_type = 0x99;
  wide.package.entries[0].key.type = wide.package.entries[1].key.type = 0x99;
  wide.package.entries[0].extra = 0xE0;
  wide.package.entries[1].extra = 0xE1;
  Bytes file = write(wide.package, wide.stored);
  const std::size_t data = wide.hello.size() + wide.packed.size();
  CHECK(Bytes(file.begin(), file.begin() + 4) == text("DBBF"));
  CHECK(u32(file, 4) == 3 && u32(file, 8) == 0);
  CHECK(u32(file, 32) == 7);            // index major version
  CHECK(u32(file, 36) == 2);            // entry count
  CHECK(u64(file, 40) == 8 + 2 * 32);   // index size
  CHECK(u32(file, 48) == 0);
  CHECK(u32(file, 52) == 3);            // index minor version
  CHECK(u64(file, 56) == 120 + data);   // index offset
  for (std::size_t at = 64; at < 120; at += 4) CHECK(u32(file, at) == 0);
  CHECK(Bytes(file.begin() + 120, file.begin() + 125) == wide.hello);
  std::size_t at = 120 + data;
  CHECK(file.size() == at + 8 + 2 * 32);
  CHECK(u32(file, at) == 1 && u32(file, at + 4) == 0x99);  // flags, shared type
  at += 8 + 32;  // the second record
  CHECK(u32(file, at) == 0x55 && u32(file, at + 4) == 0xE1 && u32(file, at + 8) == 0x66);
  CHECK(u64(file, at + 12) == 125);
  CHECK(u32(file, at + 20) == (0x80000000u | wide.packed.size()) && u32(file, at + 24) == 300);
  CHECK(u32(file, at + 28) == 0x0001FFFFu);

  // DBPF, sharing type and group: the shared values come in that order, and
  // records hold extra and instance.
  Sample both;
  both.package.index_major_version = 7;
  both.package.index_flags = kDbpfSharedType | kDbpfSharedGroup;
  both.package.shared_type = 0x99;
  both.package.shared_group = 0x88;
  for (DbpfEntry& e : both.package.entries) e.key = {0x99, 0x88, e.key.instance};
  both.package.entries[1].extra = 0xE1;
  file = write(both.package, both.stored);
  CHECK(u32(file, 32) == 7 && u32(file, 44) == 12 + 2 * 24 && u32(file, 64) == 96 + data);
  at = 96 + data;
  CHECK(u32(file, at) == 3 && u32(file, at + 4) == 0x99 && u32(file, at + 8) == 0x88);
  at += 12 + 24;
  CHECK(u32(file, at) == 0xE1 && u32(file, at + 4) == 0x66 && u32(file, at + 8) == 101);
  CHECK(u32(file, at + 12) == (0x80000000u | both.packed.size()) && u32(file, at + 16) == 300);

  // Sharing group and extra: the shared group comes before the shared extra.
  Sample tail;
  tail.package.index_flags = kDbpfSharedGroup | kDbpfSharedExtra;
  tail.package.shared_group = 0x88;
  tail.package.shared_extra = 0x77;
  for (DbpfEntry& e : tail.package.entries) {
    e.key.group = 0x88;
    e.extra = 0x77;
  }
  file = write(tail.package, tail.stored);
  at = 96 + data;
  CHECK(u32(file, at) == 6 && u32(file, at + 4) == 0x88 && u32(file, at + 8) == 0x77);
  CHECK(u32(file, at + 12) == 0x11 && u32(file, at + 16) == 0x33 && u32(file, at + 20) == 96);
}

void test_read() {
  Sample s;
  const Bytes file = write(s.package, s.stored);
  const DbpfPackage package = read(file);
  CHECK(!package.wide && package.major_version == 3 && package.index_minor_version == 3);
  CHECK(package.index_offset == s.package.index_offset && package.index_size == 64);
  CHECK(package.raw_header == Bytes(file.begin(), file.begin() + 96));
  CHECK(package.entries == s.package.entries);
  auto in = stream(file);
  CHECK(read_stored(in, package.entries[0]) == s.hello);
  CHECK(read_resource(in, package.entries[0]) == s.hello);
  CHECK(read_stored(in, package.entries[1]) == s.packed);
  CHECK(read_resource(in, package.entries[1]) == s.plain);
}

// A package read and written back is the same bytes, whatever the header's
// unknown bytes, the index flags and the entries' odd fields hold.
void test_round_trip() {
  for (const bool wide : {false, true}) {
    for (std::uint32_t flags = 0; flags < 8; ++flags) {
      Sample s;
      s.package.wide = wide;
      s.package.major_version = 2;
      s.package.minor_version = 1;
      s.package.index_major_version = 7;
      s.package.raw_header.assign(wide ? kDbbfHeaderSize : kDbpfHeaderSize, 0xA5);
      s.package.index_flags = flags;
      s.package.shared_type = 0x11;
      s.package.shared_group = 0x22;
      s.package.shared_extra = 0x77;
      for (DbpfEntry& e : s.package.entries) {
        if (flags & kDbpfSharedType) e.key.type = 0x11;
        if (flags & kDbpfSharedGroup) e.key.group = 0x22;
        e.extra = (flags & kDbpfSharedExtra) ? 0x77 : e.key.instance + 1;
      }
      s.package.entries[0].stored_size_flag = false;
      s.package.entries[0].saved = 0;
      s.package.entries[1].padding = 9;
      const Bytes file = write(s.package, s.stored);
      const std::size_t shared = (flags & 1) + (flags >> 1 & 1) + (flags >> 2 & 1);
      const std::size_t record = (wide ? 8 : 4) + 4 * (3 - shared) + 16;
      CHECK(s.package.index_size == 4 + 4 * shared + 2 * record);
      CHECK(Bytes(file.begin(), file.begin() + 4) == text(wide ? "DBBF" : "DBPF"));
      CHECK(file[12] == 0xA5 && file.size() == s.package.index_offset + s.package.index_size);

      DbpfPackage again = read(file);
      CHECK(again.wide == wide && again.major_version == 2 && again.minor_version == 1);
      CHECK(again.index_major_version == 7 && again.index_flags == flags);
      CHECK(again.entries == s.package.entries);
      auto in = stream(file);
      CHECK(read_resource(in, again.entries[1]) == s.plain);
      CHECK(write(again, s.stored) == file);
    }
  }
  // An empty package is a header and an index with no records.
  DbpfPackage empty;
  const Bytes file = write(empty, {});
  CHECK(file.size() == 96 + 8 && read(file).entries.empty());
}

void test_read_rejects_malformed_packages() {
  Sample s;
  const Bytes good = write(s.package, s.stored);
  const std::size_t index_at = s.package.index_offset;
  const auto broken = [&](auto&& change) {
    Bytes file = good;
    change(file);
    return file;
  };
  CHECK_THROWS(read({}), FormatError);
  CHECK_THROWS(read(Bytes(good.begin(), good.begin() + 95)), FormatError);
  CHECK_THROWS(read(broken([](Bytes& f) { f[3] = 'X'; })), FormatError);  // wrong magic
  CHECK_THROWS(read(broken([](Bytes& f) { f[2] = 'B'; f.resize(100); })), FormatError);  // DBBF cut short
  CHECK_THROWS(read(broken([](Bytes& f) { set32(f, 60, 2); })), FormatError);  // index version
  CHECK_THROWS(read(broken([&](Bytes& f) { set32(f, 64, f.size() - 63); })), FormatError);  // index past the end
  CHECK_THROWS(read(broken([](Bytes& f) { set32(f, 64, 0xFFFFFFF0u); })), FormatError);
  CHECK_THROWS(read(broken([](Bytes& f) { f.pop_back(); })), FormatError);
  CHECK_THROWS(read(broken([](Bytes& f) { set32(f, 36, 3); })), FormatError);  // more entries than index
  CHECK_THROWS(read(broken([](Bytes& f) { set32(f, 36, 1); })), FormatError);  // fewer
  CHECK_THROWS(read(broken([](Bytes& f) { set32(f, 44, 3); })), FormatError);  // index too small for flags
  CHECK_THROWS(read(broken([&](Bytes& f) { set32(f, index_at, 8 | kDbpfSharedExtra); })), FormatError);

  // Entries that point outside the file, name an unknown compression type or
  // give the wrong size are caught when their resource is read.
  const auto read_first = [&](auto&& change) {
    DbpfPackage package = read(good);
    change(package.entries[1]);
    auto in = stream(good);
    return read_resource(in, package.entries[1]);
  };
  CHECK(read_first([](DbpfEntry&) {}) == s.plain);
  CHECK_THROWS(read_first([&](DbpfEntry& e) { e.offset = good.size() - e.stored_size + 1; }), FormatError);
  CHECK_THROWS(read_first([](DbpfEntry& e) { e.offset = ~std::uint64_t{0}; }), FormatError);
  CHECK_THROWS(read_first([](DbpfEntry& e) { e.compression = 1; }), FormatError);
  CHECK_THROWS(read_first([](DbpfEntry& e) { e.memory_size = 299; }), FormatError);
  CHECK_THROWS(read_first([](DbpfEntry& e) { e.stored_size = 4; }), FormatError);  // stream cut short
}

void test_write_rejects_bad_packages() {
  const auto fails = [](auto&& change) {
    Sample s;
    change(s);
    try {
      write(s.package, s.stored);
    } catch (const std::invalid_argument&) {
      return true;
    }
    return false;
  };
  CHECK(!fails([](Sample&) {}));
  CHECK(fails([](Sample& s) { s.package.index_flags = 8; }));
  CHECK(fails([](Sample& s) { s.package.index_flags = kDbpfSharedType; }));
  CHECK(fails([](Sample& s) { s.package.index_flags = kDbpfSharedGroup; }));
  CHECK(fails([](Sample& s) { s.package.entries[1].extra = 1; }));
  CHECK(fails([](Sample& s) { s.stored[0].push_back(0); }));
  CHECK(fails([](Sample& s) { s.package.entries[0].stored_size = 0x80000000u; }));
  // 32-bit offsets cannot reach past 4 GiB; the check comes before any bytes are asked for.
  CHECK(fails([](Sample& s) {
    s.package.entries[0].stored_size = s.package.entries[1].stored_size = 0x7FFFFFFFu;
    s.package.entries.push_back(s.package.entries[0]);
  }));
}

}  // namespace

int main() {
  test_layout();
  test_layout_variants();
  test_read();
  test_round_trip();
  test_read_rejects_malformed_packages();
  test_write_rejects_bad_packages();
  return check_result();
}
