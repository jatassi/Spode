#include "spode/formats/png.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

#include "check.hpp"
#include "spode/formats/format_error.hpp"
#include "spode/formats/zlib_stream.hpp"

using namespace spode::formats;
using Bytes = std::vector<std::uint8_t>;

namespace {

// Reference files, assembled by a separate script (Python's zlib, with its own
// code for the row filters), so that the writer is checked against bytes it
// did not produce. The first is one opaque red pixel. The second is 8x6 with
// rows that make each of the five filters the best choice (0, 1, 2, 3, 1, 4),
// and kFiltersPixels is its image.
const Bytes kOnePixelPng = {
    0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D, 0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x01,
    0x00, 0x00, 0x00, 0x01, 0x08, 0x06, 0x00, 0x00, 0x00, 0x1F, 0x15, 0xC4, 0x89, 0x00, 0x00, 0x00, 0x0D, 0x49, 0x44, 0x41,
    0x54, 0x78, 0x9C, 0x63, 0xF8, 0xCF, 0xC0, 0xF0, 0x1F, 0x00, 0x05, 0x00, 0x01, 0xFF, 0x89, 0x99, 0x3D, 0x1D, 0x00, 0x00,
    0x00, 0x00, 0x49, 0x45, 0x4E, 0x44, 0xAE, 0x42, 0x60, 0x82,
};

const Bytes kFiltersPng = {
    0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D, 0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x08,
    0x00, 0x00, 0x00, 0x06, 0x08, 0x06, 0x00, 0x00, 0x00, 0xFE, 0x05, 0xDF, 0xFB, 0x00, 0x00, 0x00, 0x61, 0x49, 0x44, 0x41,
    0x54, 0x78, 0x9C, 0x85, 0x8A, 0x31, 0x0A, 0x80, 0x30, 0x10, 0x04, 0xEF, 0x92, 0xC8, 0xA2, 0x22, 0x5A, 0x68, 0x25, 0x08,
    0xC2, 0x81, 0x56, 0x79, 0xD0, 0xFD, 0xC6, 0xCF, 0x5A, 0x6B, 0x6B, 0x91, 0xF5, 0x05, 0xE2, 0xC0, 0x30, 0xCD, 0x48, 0x28,
    0xCA, 0x12, 0xA8, 0x5F, 0x55, 0x81, 0xB3, 0x19, 0x17, 0xF9, 0x32, 0xC8, 0x0F, 0xF1, 0x6F, 0xD0, 0x34, 0x08, 0x23, 0x8C,
    0x35, 0x8C, 0x3D, 0x8C, 0x13, 0x8C, 0x33, 0x8C, 0x2B, 0x8C, 0x1B, 0x8C, 0xA9, 0x5C, 0x72, 0x24, 0x6F, 0x34, 0xF8, 0x18,
    0xE9, 0x4B, 0xF5, 0xF8, 0x8E, 0xDB, 0x73, 0x7D, 0x7A, 0x6E, 0x8B, 0xE7, 0xEE, 0x05, 0xB6, 0xFE, 0x27, 0xB4, 0x0E, 0x9D,
    0x05, 0x77, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4E, 0x44, 0xAE, 0x42, 0x60, 0x82,
};

const Bytes kFiltersPixels = {
    0x02, 0xFE, 0x01, 0xFF, 0xFE, 0x02, 0xFF, 0x01, 0x02, 0xFE, 0x01, 0xFF, 0xFE, 0x02, 0xFF, 0x01, 0x02, 0xFE, 0x01, 0xFF,
    0xFE, 0x02, 0xFF, 0x01, 0x02, 0xFE, 0x01, 0xFF, 0xFE, 0x02, 0xFF, 0x01, 0x00, 0x07, 0x5A, 0xFF, 0x0A, 0x1B, 0x78, 0xFF,
    0x14, 0x2F, 0x96, 0xFF, 0x1E, 0x43, 0xB4, 0xFF, 0x28, 0x57, 0xD2, 0xFF, 0x32, 0x6B, 0xF0, 0xFF, 0x3C, 0x7F, 0x0E, 0xFF,
    0x46, 0x93, 0x2C, 0xFF, 0x00, 0x07, 0x5A, 0xFF, 0x0A, 0x1B, 0x78, 0xFF, 0x14, 0x2F, 0x96, 0xFF, 0x1E, 0x43, 0xB4, 0xFF,
    0x28, 0x57, 0xD2, 0xFF, 0x32, 0x6B, 0xF0, 0xFF, 0x3C, 0x7F, 0x0E, 0xFF, 0x46, 0x93, 0x2C, 0xFF, 0x00, 0x03, 0x2D, 0x7F,
    0x05, 0x0F, 0x52, 0xBF, 0x0C, 0x1F, 0x74, 0xDF, 0x15, 0x31, 0x94, 0xEF, 0x1E, 0x44, 0xB3, 0xF7, 0x28, 0x57, 0xD1, 0xFB,
    0x32, 0x6B, 0x6F, 0xFD, 0x3C, 0x7F, 0x4D, 0xFE, 0x04, 0x10, 0x00, 0xFF, 0x07, 0x17, 0x24, 0xFE, 0x10, 0x1E, 0x48, 0xFD,
    0x1F, 0x25, 0x6C, 0xFC, 0x34, 0x2C, 0x90, 0xFB, 0x4F, 0x33, 0xB4, 0xFA, 0x70, 0x3A, 0xD8, 0xF9, 0x97, 0x41, 0xFC, 0xF8,
    0x02, 0x00, 0x00, 0x80, 0x08, 0x5A, 0x2E, 0x81, 0x12, 0xB4, 0x5C, 0x84, 0x1E, 0x0E, 0x8A, 0x89, 0x2E, 0x68, 0xB8, 0x90,
    0x40, 0xC2, 0xE6, 0x99, 0x56, 0x1C, 0x14, 0xA4, 0x6E, 0x76, 0x42, 0xB1,
};

constexpr std::size_t kSignatureSize = 8;

std::uint32_t big32(const Bytes& bytes, std::size_t at) {
  return std::uint32_t{bytes[at]} << 24 | std::uint32_t{bytes[at + 1]} << 16 | std::uint32_t{bytes[at + 2]} << 8 | bytes[at + 3];
}

void append_chunk(Bytes& file, std::string_view type, const Bytes& data) {
  std::array<char, 4> name{};
  std::copy_n(type.begin(), 4, name.begin());
  const std::uint32_t size = static_cast<std::uint32_t>(data.size()), checksum = png_checksum(name, data);
  for (int shift = 24; shift >= 0; shift -= 8) file.push_back(static_cast<std::uint8_t>(size >> shift));
  file.insert(file.end(), type.begin(), type.end());
  file.insert(file.end(), data.begin(), data.end());
  for (int shift = 24; shift >= 0; shift -= 8) file.push_back(static_cast<std::uint8_t>(checksum >> shift));
}

// A PNG built by hand from a header's last five bytes and filtered rows, to make files the writer never would.
Bytes assemble(std::uint32_t width, std::uint32_t height, const Bytes& format, const Bytes& filtered,
               std::string_view extra_chunk = {}) {
  Bytes file(kOnePixelPng.begin(), kOnePixelPng.begin() + kSignatureSize);
  Bytes header = {0, 0, 0, static_cast<std::uint8_t>(width), 0, 0, 0, static_cast<std::uint8_t>(height)};
  header.insert(header.end(), format.begin(), format.end());
  append_chunk(file, "IHDR", header);
  if (!extra_chunk.empty()) append_chunk(file, extra_chunk, {1, 2, 3});
  append_chunk(file, "IDAT", zlib_deflate(filtered));
  append_chunk(file, "IEND", {});
  return file;
}

const Bytes kRgba8 = {8, 6, 0, 0, 0};

// Deterministic bytes that do not compress.
Bytes noise(std::size_t size, std::uint32_t seed) {
  Bytes out(size);
  for (auto& byte : out) {
    seed = seed * 1664525u + 1013904223u;
    byte = static_cast<std::uint8_t>(seed >> 24);
  }
  return out;
}

void test_reference_files() {
  const PngImage one = read_png(kOnePixelPng);
  CHECK(one.width == 1 && one.height == 1 && one.rgba == Bytes({255, 0, 0, 255}) && one.trailing.empty());
  CHECK(write_png(one) == kOnePixelPng);

  const PngImage filters = read_png(kFiltersPng);
  CHECK(filters.width == 8 && filters.height == 6 && filters.rgba == kFiltersPixels);
  CHECK(write_png(filters) == kFiltersPng);
  // The writer starts from pixels alone, so this also checks its choice of filter for every row.
  PngImage fresh;
  fresh.width = 8;
  fresh.height = 6;
  fresh.rgba = kFiltersPixels;
  CHECK(write_png(fresh) == kFiltersPng);
}

void test_round_trips() {
  for (const auto& [width, height] : std::vector<std::pair<std::uint32_t, std::uint32_t>>{{1, 1}, {3, 2}, {1, 7}, {128, 128}}) {
    PngImage image;
    image.width = width;
    image.height = height;
    image.rgba = noise(std::size_t{width} * height * 4, width * 31 + height);
    const Bytes file = write_png(image);
    CHECK(read_png(file) == image);
  }
}

void test_image_data_is_split_into_chunks() {
  PngImage image;
  image.width = image.height = 128;
  image.rgba = noise(128 * 128 * 4, 7);  // does not compress, so the image data is about 64 KiB
  const Bytes file = write_png(image);
  std::size_t at = kSignatureSize + 12 + 13, chunks = 0;
  while (std::string_view(reinterpret_cast<const char*>(file.data()) + at + 4, 4) == "IDAT") {
    const std::uint32_t size = big32(file, at);
    at += 12 + size;
    ++chunks;
    const bool last = std::string_view(reinterpret_cast<const char*>(file.data()) + at + 4, 4) != "IDAT";
    CHECK(last ? size >= 1 && size <= 8192 : size == 8192);
  }
  CHECK(chunks == 9);
  CHECK(read_png(file) == image);
}

void test_trailing_chunks_are_kept() {
  PngImage image = read_png(kOnePixelPng);
  // A chunk after the end marker keeps its checksum field even though it is not the chunk's checksum.
  image.trailing.push_back({{'s', 'p', 'O', 'r'}, {1, 2, 3}, 0xDEADBEEF});
  image.trailing.push_back({{'a', 'b', 'c', 'd'}, {}, 7});
  const Bytes file = write_png(image);
  CHECK(file.size() == kOnePixelPng.size() + 15 + 12);
  CHECK(Bytes(file.end() - 27, file.end()) == Bytes({0, 0, 0, 3, 's', 'p', 'O', 'r', 1, 2, 3, 0xDE, 0xAD, 0xBE, 0xEF,
                                                      0, 0, 0, 0, 'a', 'b', 'c', 'd', 0, 0, 0, 7}));
  CHECK(read_png(file) == image);
}

void test_read_rejects_what_it_does_not_cover() {
  const Bytes row = {0, 255, 0, 0, 255};  // filter 0, one RGBA pixel
  CHECK(read_png(assemble(1, 1, kRgba8, row)).rgba == Bytes({255, 0, 0, 255}));  // the helper makes valid files

  CHECK_THROWS(read_png(Bytes{}), FormatError);
  Bytes file = kOnePixelPng;
  file[1] = 'p';  // signature
  CHECK_THROWS(read_png(file), FormatError);
  CHECK_THROWS(read_png(Bytes(kOnePixelPng.begin(), kOnePixelPng.begin() + 8)), FormatError);   // no chunks
  CHECK_THROWS(read_png(Bytes(kOnePixelPng.begin(), kOnePixelPng.end() - 1)), FormatError);     // cut inside a chunk
  CHECK_THROWS(read_png(Bytes(kOnePixelPng.begin(), kOnePixelPng.end() - 12)), FormatError);    // no end marker
  for (const std::size_t at : {std::size_t{16}, std::size_t{30}, kOnePixelPng.size() - 20, kOnePixelPng.size() - 1}) {
    file = kOnePixelPng;
    file[at] ^= 1;  // inside the header, its checksum, the image data, and the end marker's checksum
    CHECK_THROWS(read_png(file), FormatError);
  }
  CHECK_THROWS(read_png(assemble(1, 1, {8, 2, 0, 0, 0}, {0, 255, 0, 0})), FormatError);     // RGB without alpha
  CHECK_THROWS(read_png(assemble(1, 1, {16, 6, 0, 0, 0}, Bytes(9))), FormatError);          // 16 bits a channel
  CHECK_THROWS(read_png(assemble(1, 1, {8, 6, 0, 0, 1}, row)), FormatError);                // interlaced
  CHECK_THROWS(read_png(assemble(0, 1, kRgba8, {0})), FormatError);                         // no width
  CHECK_THROWS(read_png(assemble(1, 1, kRgba8, row, "tEXt")), FormatError);                 // another chunk before the end
  CHECK_THROWS(read_png(assemble(1, 1, kRgba8, {5, 255, 0, 0, 255})), FormatError);         // filter 5
  CHECK_THROWS(read_png(assemble(1, 1, kRgba8, {0, 255, 0, 0})), FormatError);              // too little image data
  CHECK_THROWS(read_png(assemble(1, 1, kRgba8, {0, 255, 0, 0, 255, 0})), FormatError);      // too much image data
  CHECK_THROWS(read_png(assemble(1, 2, kRgba8, row)), FormatError);                         // a row missing
  // A side over the limit, in a header whose checksum is right.
  Bytes huge(kOnePixelPng.begin(), kOnePixelPng.begin() + kSignatureSize);
  append_chunk(huge, "IHDR", {0, 0, 0x20, 0x01, 0, 0, 0, 1, 8, 6, 0, 0, 0});
  append_chunk(huge, "IDAT", zlib_deflate(row));
  append_chunk(huge, "IEND", {});
  CHECK_THROWS(read_png(huge), FormatError);
  // Bytes after the image data's zlib stream, inside the same chunk.
  Bytes padded(kOnePixelPng.begin(), kOnePixelPng.begin() + kSignatureSize + 25);
  Bytes stream = zlib_deflate(row);
  stream.push_back(0);
  append_chunk(padded, "IDAT", stream);
  append_chunk(padded, "IEND", {});
  CHECK_THROWS(read_png(padded), FormatError);
}

void test_write_rejects_bad_images() {
  PngImage image;
  CHECK_THROWS(write_png(image), std::invalid_argument);  // empty
  image.width = image.height = 2;
  image.rgba.assign(15, 0);
  CHECK_THROWS(write_png(image), std::invalid_argument);  // one byte short
  image.rgba.assign(16, 0);
  CHECK(read_png(write_png(image)) == image);
  image.width = kPngMaxSide + 1;
  CHECK_THROWS(write_png(image), std::invalid_argument);
}

void test_zlib_stream() {
  const Bytes data = noise(1000, 3);
  Bytes stream = zlib_deflate(data);
  std::size_t consumed = 0;
  stream.push_back(0xAA);  // a byte after the stream is left alone and not counted
  CHECK(zlib_inflate(stream, 1000, &consumed) == data && consumed == stream.size() - 1);
  CHECK(zlib_inflate(zlib_deflate({}), 0).empty());
  CHECK_THROWS(zlib_inflate(stream, 999), FormatError);                                                // more data than allowed
  CHECK_THROWS(zlib_inflate(std::span(stream).first(stream.size() / 2), 1000), FormatError);          // ends early
  CHECK_THROWS(zlib_inflate(Bytes{}, 1000), FormatError);
  stream[0] ^= 0x0F;
  CHECK_THROWS(zlib_inflate(stream, 1000), FormatError);                                               // not a zlib header
  // A stream from Python's zlib with the same settings.
  CHECK(zlib_deflate(Bytes(20, 'a')) == Bytes({0x78, 0x9C, 0x4B, 0x4C, 0xC4, 0x04, 0x00, 0x4F, 0xA6, 0x07, 0x95}));
}

}  // namespace

int main() {
  test_reference_files();
  test_round_trips();
  test_image_data_is_split_into_chunks();
  test_trailing_chunks_are_kept();
  test_read_rejects_what_it_does_not_cover();
  test_write_rejects_bad_images();
  test_zlib_stream();
  return check_result();
}
