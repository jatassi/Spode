#include "spode/formats/rw4.hpp"

#include <cstdint>
#include <stdexcept>
#include <vector>

#include "check.hpp"
#include "spode/formats/format_error.hpp"

using namespace spode::formats;
using Bytes = std::vector<std::uint8_t>;

namespace {

std::uint32_t word(const Bytes& bytes, std::size_t at) {
  return bytes[at] | bytes[at + 1] << 8 | bytes[at + 2] << 16 | std::uint32_t{bytes[at + 3]} << 24;
}

void set_word(Bytes& bytes, std::size_t at, std::uint32_t value) {
  for (int i = 0; i < 4; ++i) bytes[at + i] = static_cast<std::uint8_t>(value >> (8 * i));
}

// A model with two typed sections around a buffer, and one sub-reference.
Rw4File sample_model() {
  Rw4File file;
  file.kind = kRw4KindModel;
  file.unknown_64 = 0x00C00398;
  file.types = {0x20005, 0x2000B};
  file.sections = {{0x2000B, 16, {1, 2, 3, 4, 5}}, {kRw4BaseResource, 4, {9, 8, 7, 6, 5, 4}}, {0x20005, 4, {0xAA, 0xBB}}};
  file.sub_references = {{2, 1}};
  return file;
}

// The header ends at 0x98 + 28 + (12 + 7 * 4) + 36 + 28 + 12 = 0x124.
void test_layout() {
  const Rw4Layout layout = rw4_layout(sample_model());
  CHECK(layout.section_offsets.size() == 3);
  CHECK(layout.section_offsets[0] == 0x130);  // the next multiple of 16
  CHECK(layout.section_offsets[2] == 0x138);  // after 5 bytes, the next multiple of 4
  CHECK(layout.table_offset == 0x13C);        // after 2 bytes, the next multiple of 4
  CHECK(layout.sub_references_offset == 0x13C + 3 * 24);
  CHECK(layout.buffers_offset == 0x184 + 8 + 24);  // one sub-reference and its spare bytes
  CHECK(layout.section_offsets[1] == 0x1A4);
  CHECK(layout.file_size == 0x1AA);
}

void test_written_bytes() {
  const Rw4File file = sample_model();
  const Bytes bytes = write_rw4(file);
  CHECK(bytes.size() == 0x1AA);
  CHECK(bytes[0] == 0x89 && bytes[1] == 'R' && bytes[2] == 'W' && bytes[3] == '4');
  CHECK(word(bytes, 0x1C) == kRw4KindModel);
  CHECK(word(bytes, 0x20) == 3 && word(bytes, 0x24) == 3);
  CHECK(word(bytes, 0x28) == 16 && word(bytes, 0x48) == 16);
  CHECK(word(bytes, 0x30) == 0x13C);
  CHECK(word(bytes, 0x44) == 0x1A4);
  CHECK(word(bytes, 0x4C) == 6);  // the buffers' size
  CHECK(word(bytes, 0x50) == 4);
  CHECK(word(bytes, 0x64) == 0x00C00398);
  // The type list: seven types, the five fixed ones first.
  CHECK(word(bytes, 0xB4) == 0x10005 && word(bytes, 0xB8) == 7);
  CHECK(word(bytes, 0xC4) == kRw4BaseResource && word(bytes, 0xD4) == 0x20005 && word(bytes, 0xD8) == 0x2000B);
  // The sub-references' header: count, two zeros, end, start, count.
  CHECK(word(bytes, 0x100) == 0x10007 && word(bytes, 0x104) == 1);
  CHECK(word(bytes, 0x110) == 0x18C && word(bytes, 0x114) == 0x184 && word(bytes, 0x118) == 1);
  CHECK(word(bytes, 0x184) == 2 && word(bytes, 0x188) == 1);
  // Section data, with zeros between sections.
  CHECK(bytes[0x130] == 1 && bytes[0x134] == 5 && bytes[0x135] == 0 && bytes[0x138] == 0xAA);
  CHECK(bytes[0x1A4] == 9 && bytes[0x1A9] == 4);
  // Table rows: offset, zero, size, alignment, index into the type list, type.
  CHECK(word(bytes, 0x13C) == 0x130 && word(bytes, 0x144) == 5 && word(bytes, 0x148) == 16);
  CHECK(word(bytes, 0x14C) == 6 && word(bytes, 0x150) == 0x2000B);
  // A buffer's offset counts from the first buffer, and its type index is 1.
  CHECK(word(bytes, 0x154) == 0 && word(bytes, 0x15C) == 6 && word(bytes, 0x164) == 1);
  CHECK(word(bytes, 0x168) == kRw4BaseResource);
  CHECK(word(bytes, 0x16C + 16) == 5 && word(bytes, 0x16C + 20) == 0x20005);
}

void test_round_trip() {
  const Rw4File file = sample_model();
  CHECK(read_rw4(write_rw4(file)) == file);

  Rw4File texture;
  texture.kind = kRw4KindTexture;
  texture.unknown_64 = 0x1B8;
  texture.types = {0x20003};
  texture.sections = {{kRw4BaseResource, 4, Bytes(64, 0x55)}, {0x20003, 4, Bytes(32, 1)}};
  Bytes bytes = write_rw4(texture);
  CHECK(word(bytes, 0x28) == 4 && word(bytes, 0x48) == 4 && word(bytes, 0x50) == 4);
  CHECK(word(bytes, 0xE4) == kRw4KindTexture);  // repeated in the external arenas
  CHECK(read_rw4(bytes) == texture);

  // A file with types it does not use, out of order, and no buffers.
  Rw4File special;
  special.kind = kRw4KindSpecial;
  special.types = {0x70002, 0xFF0000, 0x70001};
  special.sections = {{0x70001, 16, Bytes(7, 3)}};
  bytes = write_rw4(special);
  CHECK(word(bytes, 0x28) == 16 && word(bytes, 0x50) == 1);
  CHECK(word(bytes, 0x4C) == 0 && word(bytes, 0x44) == bytes.size());
  CHECK(read_rw4(bytes) == special);

  const Rw4File empty;
  CHECK(read_rw4(write_rw4(empty)) == empty);
}

void test_writer_refuses() {
  Rw4File file = sample_model();
  file.sections[0].type = 0x70001;  // not in the type list
  CHECK_THROWS(write_rw4(file), std::invalid_argument);
  file = sample_model();
  file.sections[0].alignment = 12;
  CHECK_THROWS(write_rw4(file), std::invalid_argument);
  file.sections[0].alignment = 0;
  CHECK_THROWS(rw4_layout(file), std::invalid_argument);
  // Two sections that fit apart but pass 4 GB once the second is aligned.
  file = sample_model();
  file.sections[2].alignment = 0x80000000;
  file.sections.push_back({0x20005, 0x80000000, {1}});
  file.sections.push_back({0x20005, 0x80000000, {1}});
  CHECK_THROWS(rw4_layout(file), std::invalid_argument);
}

void test_reader_rejects() {
  const Bytes good = write_rw4(sample_model());
  CHECK_THROWS(read_rw4(Bytes{}), FormatError);
  CHECK_THROWS(read_rw4(Bytes(good.begin(), good.begin() + 0x60)), FormatError);
  CHECK_THROWS(read_rw4(Bytes(good.begin(), good.end() - 1)), FormatError);

  Bytes bad = good;
  bad[1] = 'X';  // the signature
  CHECK_THROWS(read_rw4(bad), FormatError);
  bad = good;
  bad.push_back(0);  // bytes after the last buffer
  CHECK_THROWS(read_rw4(bad), FormatError);
  bad = good;
  bad[0x136] = 1;  // the bytes between sections must be zero
  CHECK_THROWS(read_rw4(bad), FormatError);
  bad = good;
  set_word(bad, 0x54, 7);  // a header field that is the same in every file
  CHECK_THROWS(read_rw4(bad), FormatError);
  bad = good;
  set_word(bad, 0x20, 2);  // the first section count
  CHECK_THROWS(read_rw4(bad), FormatError);
  bad = good;
  set_word(bad, 0x24, 0x10000000);  // more sections than the file can hold
  CHECK_THROWS(read_rw4(bad), FormatError);
  bad = good;
  set_word(bad, 0xB8, 0x40000000);  // more types than the file can hold
  CHECK_THROWS(read_rw4(bad), FormatError);
  bad = good;
  set_word(bad, 0x144, 0x7FFFFFFF);  // a section's size
  CHECK_THROWS(read_rw4(bad), FormatError);
  bad = good;
  set_word(bad, 0x140, 1);  // the table field that is always zero
  CHECK_THROWS(read_rw4(bad), FormatError);
  bad = good;
  set_word(bad, 0x14C, 5);  // a section's index into the type list
  CHECK_THROWS(read_rw4(bad), FormatError);
  bad = good;
  set_word(bad, 0x148, 3);  // an alignment that is not a power of two
  CHECK_THROWS(read_rw4(bad), FormatError);
  bad = good;
  set_word(bad, 0x148, 0x80000000);  // an alignment that would make the file 2 GB
  CHECK_THROWS(read_rw4(bad), FormatError);
  // Three rows that each name most of the file: each fits, together they do not.
  bad = good;
  for (const std::size_t row : {0x13C, 0x154, 0x16C}) {
    set_word(bad, row, 0);
    set_word(bad, row + 8, 0x100);
    set_word(bad, row + 16, 5);
    set_word(bad, row + 20, 0x20005);
  }
  CHECK_THROWS(read_rw4(bad), FormatError);
  bad = good;
  set_word(bad, 0x104, 0x30000000);  // more sub-references than the file can hold
  CHECK_THROWS(read_rw4(bad), FormatError);
}

}  // namespace

int main() {
  test_layout();
  test_written_bytes();
  test_round_trip();
  test_writer_refuses();
  test_reader_rejects();
  return check_result();
}
