#include "spode/formats/creation_png.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

#include "check.hpp"
#include "spode/formats/format_error.hpp"
#include "spode/formats/zlib_stream.hpp"

using namespace spode::formats;
using Bytes = std::vector<std::uint8_t>;

namespace {

constexpr std::size_t kImageBytes = 128 * 128 * 4;

// Deterministic bytes. The expected values below were computed for these images by a separate Python port
// of the public 2008 decoder and encoder, so the scheme is checked against an implementation other than ours.
Bytes noise(std::size_t size, std::uint32_t seed) {
  Bytes out(size);
  for (auto& byte : out) {
    seed = seed * 1664525u + 1013904223u;
    byte = static_cast<std::uint8_t>(seed >> 24);
  }
  return out;
}

std::uint32_t fnv1a(std::span<const std::uint8_t> bytes) {
  std::uint32_t hash = 0x811C9DC5;
  for (const std::uint8_t byte : bytes) hash = (hash ^ byte) * 0x01000193u;
  return hash;
}

Bytes text(std::string_view s, int times) {
  Bytes out;
  for (int i = 0; i < times; ++i) out.insert(out.end(), s.begin(), s.end());
  return out;
}

PngImage image_of(const Bytes& rgba) {
  PngImage image;
  image.width = image.height = 128;
  image.rgba = rgba;
  return image;
}

Creation pixel_creation() {
  Creation creation;
  creation.rgba = noise(kImageBytes, 42);
  creation.data = text("spode test payload ", 20);
  return creation;
}

// The hidden bits of a pixel-stored creation, to corrupt and hide again.
Bytes hidden_bits_of(const Creation& creation) { return extract_hidden_bits(write_creation(creation).rgba); }

std::optional<Creation> read_with_bits(const Bytes& bits) {
  PngImage image = image_of(noise(kImageBytes, 42));
  embed_hidden_bits(image.rgba, bits);
  return read_creation(image);
}

void test_hidden_bits() {
  const Bytes image = noise(kImageBytes, 42);
  const Bytes bits = extract_hidden_bits(image);
  CHECK(bits.size() == kHiddenBytes && kHiddenBytes == 8192 && (bits.back() & 0x80) == 0);
  CHECK(Bytes(bits.begin(), bits.begin() + 8) == Bytes({0x3C, 0xF4, 0x03, 0x62, 0xF5, 0x2F, 0x58, 0x7A}));
  CHECK(fnv1a(std::span(bits).first(8191)) == 0xF1CB0378);

  // Hiding other bits changes only lowest bits, never touches the one byte the walk skips (the first
  // pixel's blue), and gives the same bits back.
  Bytes other = noise(kHiddenBytes, 5);
  other.back() &= 0x7F;
  Bytes changed = image;
  embed_hidden_bits(changed, other);
  CHECK(extract_hidden_bits(changed) == other);
  bool only_lowest_bits = true;
  for (std::size_t i = 0; i < kImageBytes; ++i) only_lowest_bits &= (changed[i] | 1) == (image[i] | 1);
  CHECK(only_lowest_bits && changed != image);
  for (const std::uint8_t fill : {0x00, 0xFF}) {
    Bytes flat(kImageBytes, fill);
    embed_hidden_bits(flat, other);
    CHECK(flat[2] == fill && extract_hidden_bits(flat) == other);
  }

  CHECK_THROWS(extract_hidden_bits(Bytes(kImageBytes - 4)), std::invalid_argument);
  CHECK_THROWS(embed_hidden_bits(changed, Bytes(kHiddenBytes - 1)), std::invalid_argument);
  other.back() |= 0x80;
  CHECK_THROWS(embed_hidden_bits(changed, other), std::invalid_argument);
  Bytes small(16);
  CHECK_THROWS(embed_hidden_bits(small, Bytes(kHiddenBytes)), std::invalid_argument);
}

void test_pixel_storage() {
  const Creation creation = pixel_creation();
  const PngImage image = write_creation(creation);
  CHECK(image.width == 128 && image.height == 128 && image.trailing.empty());
  // The reference encoder's image for the same thumbnail and data.
  CHECK(fnv1a(image.rgba) == 0x64FD1C9F);
  CHECK(Bytes(image.rgba.begin(), image.rgba.begin() + 8) == Bytes({0x40, 0x16, 0x93, 0x38, 0x60, 0x06, 0x73, 0x1F}));

  // The hidden stream: magic, size, compressed data, magic, CRC-64, zeros.
  const Bytes bits = extract_hidden_bits(image.rgba);
  const Bytes compressed = zlib_deflate(creation.data);
  CHECK(compressed.size() == 32);
  Bytes expected = {0x16, 0x0D, 0x45, 0x02, 32, 0, 0, 0};
  expected.insert(expected.end(), compressed.begin(), compressed.end());
  for (const std::uint8_t byte : {0x16, 0x0D, 0x45, 0x02, 0x1F, 0x7A, 0x73, 0xD1, 0xA7, 0x9E, 0x1D, 0xE5}) expected.push_back(byte);
  expected.resize(kHiddenBytes, 0);
  CHECK(bits == expected);

  const std::optional<Creation> read = read_creation(image);
  CHECK(read && read->storage == CreationStorage::Pixels && read->data == creation.data && read->rgba == image.rgba);
  CHECK(read && write_creation(*read) == image);

  // Empty data and data that just fits. Noise does not compress, and zlib stores it with 11 bytes added.
  Creation edge = creation;
  edge.data.clear();
  CHECK(read_creation(write_creation(edge))->data.empty());
  edge.data = noise(kHiddenCapacity - 11, 9);
  CHECK(zlib_deflate(edge.data).size() == kHiddenCapacity);
  CHECK(read_creation(write_creation(edge))->data == edge.data);
  edge.data.push_back(0);
  CHECK_THROWS(write_creation(edge), std::length_error);
}

void test_read_rejects_malformed_hidden_data() {
  const Bytes good = hidden_bits_of(pixel_creation());
  CHECK(read_with_bits(good).has_value());
  const auto with = [&](std::size_t at, std::uint8_t value) {
    Bytes bits = good;
    bits[at] = value;
    return bits;
  };
  CHECK(!read_with_bits(with(0, 0x17)).has_value());                      // no magic: not a creation
  CHECK_THROWS(read_with_bits(with(4, 31)), FormatError);                 // size one short: the data ends early
  CHECK_THROWS(read_with_bits(with(4, 33)), FormatError);                 // size one over
  CHECK_THROWS(read_with_bits(with(20, good[20] ^ 0x40)), FormatError);   // damaged data
  CHECK_THROWS(read_with_bits(with(8 + 32, 0x17)), FormatError);          // second magic
  CHECK_THROWS(read_with_bits(with(8 + 32 + 4, good[44] ^ 1)), FormatError);   // CRC-64, first byte
  CHECK_THROWS(read_with_bits(with(8 + 32 + 11, good[51] ^ 1)), FormatError);  // CRC-64, last byte
  CHECK_THROWS(read_with_bits(with(8 + 32 + 12, 1)), FormatError);        // a bit right after the trailer
  CHECK_THROWS(read_with_bits(with(kHiddenBytes - 1, 0x40)), FormatError);  // the very last hidden bit

  // A stream that is right in every other way, but whose declared size takes in a byte after the zlib data.
  const Bytes compressed = zlib_deflate(pixel_creation().data);
  Bytes padded = {0x16, 0x0D, 0x45, 0x02, static_cast<std::uint8_t>(compressed.size() + 1), 0, 0, 0};
  padded.insert(padded.end(), compressed.begin(), compressed.end());
  padded.push_back(0);
  std::uint64_t crc = ~std::uint64_t{0};  // CRC-64 as the format has it, over the data and the added byte
  for (std::size_t i = 8; i < padded.size(); ++i) {
    crc ^= std::uint64_t{padded[i]} << 56;
    for (int bit = 0; bit < 8; ++bit) crc = (crc >> 63) != 0 ? (crc << 1) ^ 0x42F0E1EBA9EA3693u : crc << 1;
  }
  for (const std::uint8_t byte : {0x16, 0x0D, 0x45, 0x02}) padded.push_back(byte);
  for (int shift = 0; shift < 64; shift += 8) padded.push_back(static_cast<std::uint8_t>(crc >> shift));
  padded.resize(kHiddenBytes, 0);
  CHECK_THROWS(read_with_bits(padded), FormatError);

  // A declared size over the capacity means the data was cut off; the image then passes through untouched.
  Bytes bits = good;
  bits[4] = static_cast<std::uint8_t>((kHiddenCapacity + 1) & 0xFF);
  bits[5] = static_cast<std::uint8_t>((kHiddenCapacity + 1) >> 8);
  const std::optional<Creation> cut = read_with_bits(bits);
  CHECK(cut && cut->storage == CreationStorage::CutOff && cut->data.empty());
  CHECK(cut && write_creation(*cut).rgba == cut->rgba && extract_hidden_bits(cut->rgba) == bits);
  bits[4] = static_cast<std::uint8_t>(kHiddenCapacity & 0xFF);  // at the capacity it must be complete, and is not
  CHECK_THROWS(read_with_bits(bits), FormatError);

  // Other images are not creations.
  PngImage wrong_size = image_of(noise(kImageBytes, 42));
  wrong_size.width = 64;
  wrong_size.height = 256;
  CHECK(!read_creation(wrong_size).has_value());
  PngImage with_chunk = write_creation(pixel_creation());
  with_chunk.trailing.push_back({{'t', 'E', 'X', 't'}, {}, 0});
  CHECK_THROWS(read_creation(with_chunk), FormatError);  // hidden data and a chunk that would not be written back
  with_chunk.rgba = noise(kImageBytes, 42);
  CHECK(!read_creation(with_chunk).has_value());  // no hidden data: just a PNG with a chunk
}

void test_chunk_storage() {
  Creation creation;
  creation.rgba = noise(kImageBytes, 1);
  creation.storage = CreationStorage::Chunk;
  creation.data = noise(20000, 2);  // too large for the pixels
  creation.chunk_checksum = 0x12345678;
  const PngImage image = write_creation(creation);
  CHECK(image.rgba == creation.rgba && image.trailing.size() == 1);
  const PngChunk& chunk = image.trailing.front();
  const Bytes compressed = zlib_deflate(creation.data);
  // Magic, zero, the compressed data, its size, magic.
  Bytes expected = {0xCE, 0xC7, 0xAD, 0xE6, 0, 0, 0, 0};
  expected.insert(expected.end(), compressed.begin(), compressed.end());
  for (int shift = 0; shift < 32; shift += 8) expected.push_back(static_cast<std::uint8_t>(compressed.size() >> shift));
  for (const std::uint8_t byte : {0xCE, 0xC7, 0xAD, 0xE6}) expected.push_back(byte);
  CHECK(chunk.type == (std::array<char, 4>{'s', 'p', 'O', 'r'}) && chunk.data == expected && chunk.checksum == 0x12345678);
  CHECK(read_creation(image) == creation);

  // The second magic value, with bytes between the data and the trailer; the size counts them.
  creation.chunk_magic = kCreationChunkMagicServer;
  creation.chunk_extra = {9, 8, 7, 6};
  const PngImage server = write_creation(creation);
  const Bytes& data = server.trailing.front().data;
  CHECK(Bytes(data.begin(), data.begin() + 4) == Bytes({0x5C, 0xA3, 0xF1, 0xE6}));
  CHECK(Bytes(data.end() - 12, data.end() - 8) == Bytes({9, 8, 7, 6}));
  CHECK(data[data.size() - 8] == ((compressed.size() + 4) & 0xFF) && data[data.size() - 7] == ((compressed.size() + 4) >> 8));
  CHECK(read_creation(server) == creation);

  const auto read_with = [&](std::size_t at, std::uint8_t value) {
    PngImage bad = image;
    bad.trailing.front().data[at] = value;
    return read_creation(bad);
  };
  const std::size_t size = chunk.data.size();
  CHECK_THROWS(read_with(0, 0xCF), FormatError);                        // unknown magic
  CHECK_THROWS(read_with(4, 1), FormatError);                           // the zero field
  CHECK_THROWS(read_with(size - 8, chunk.data[size - 8] ^ 1), FormatError);  // size
  CHECK_THROWS(read_with(size - 1, 0xE7), FormatError);                 // closing magic
  CHECK_THROWS(read_with(8, 0), FormatError);                           // not a zlib stream
  PngImage bad = image;
  bad.trailing.front().data.resize(15);
  CHECK_THROWS(read_creation(bad), FormatError);
  bad = image;
  bad.trailing.push_back({{'t', 'E', 'X', 't'}, {}, 0});
  CHECK_THROWS(read_creation(bad), FormatError);
}

void test_write_rejects_inconsistent_creations() {
  Creation creation = pixel_creation();
  creation.rgba.pop_back();
  CHECK_THROWS(write_creation(creation), std::invalid_argument);
  creation = pixel_creation();
  creation.chunk_extra = {1};
  CHECK_THROWS(write_creation(creation), std::invalid_argument);
  creation = pixel_creation();
  creation.chunk_checksum = 1;
  CHECK_THROWS(write_creation(creation), std::invalid_argument);
  creation = pixel_creation();
  creation.storage = CreationStorage::CutOff;
  CHECK_THROWS(write_creation(creation), std::invalid_argument);
  creation.storage = CreationStorage::Chunk;
  creation.chunk_magic = 1;
  CHECK_THROWS(write_creation(creation), std::invalid_argument);
}

}  // namespace

int main() {
  test_hidden_bits();
  test_pixel_storage();
  test_read_rejects_malformed_hidden_data();
  test_chunk_storage();
  test_write_rejects_inconsistent_creations();
  return check_result();
}
