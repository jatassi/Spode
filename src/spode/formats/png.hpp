#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace spode::formats {

// A reader and writer for the one kind of PNG the original game writes for a
// creation: 8 bits a channel, RGBA, not interlaced, with no chunks other than
// the header, the image data and the end marker. The game adds chunks of its
// own after the end marker, which are kept.
//
// The writer makes the choices libpng makes by default: for each row the
// filter with the smallest sum of absolute values, zlib_deflate()'s settings,
// and image data split into chunks of 8192 bytes. The game's PNGs are written
// that way, so reading one and writing it back gives the same bytes.

struct PngChunk {
  std::array<char, 4> type{};
  std::vector<std::uint8_t> data;
  // The checksum field as stored. It is kept instead of computed because the
  // chunk the game adds carries a value that is not the PNG checksum of the
  // chunk, by a rule that is not known. png_checksum() gives the standard one.
  std::uint32_t checksum = 0;
  bool operator==(const PngChunk&) const = default;
};

struct PngImage {
  std::uint32_t width = 0;
  std::uint32_t height = 0;
  // Four bytes a pixel (red, green, blue, alpha), rows from the top.
  std::vector<std::uint8_t> rgba;
  // Chunks that follow the end marker, in order.
  std::vector<PngChunk> trailing;
  bool operator==(const PngImage&) const = default;
};

// The checksum the PNG format defines for a chunk.
std::uint32_t png_checksum(const std::array<char, 4>& type, std::span<const std::uint8_t> data);

// The largest width and height read_png() accepts.
inline constexpr std::uint32_t kPngMaxSide = 8192;

// Reads a PNG. Throws FormatError if the file is malformed, a checksum up to
// the end marker is wrong, or it is a kind of PNG this reader does not cover.
PngImage read_png(std::span<const std::uint8_t> file);

// Writes a PNG. Throws std::invalid_argument if a side is zero or over
// kPngMaxSide, or `rgba` is not width * height * 4 bytes.
std::vector<std::uint8_t> write_png(const PngImage& image);

}  // namespace spode::formats
