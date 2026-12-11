#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "spode/formats/png.hpp"

namespace spode::formats {

// The original game saves a creation (a creature, building, vehicle and so
// on) as a 128x128 PNG of its thumbnail that also carries the creation's
// data, zlib-compressed. Small data is hidden in the pixels: one bit in the
// lowest bit of each color byte, visited in a scrambled order and masked with
// a running hash. Data too large for that goes in a "spOr" chunk after the
// PNG's end marker, and the pixels are left alone.
//
// The hiding scheme follows the public decoder by ymgve and rick (2008) and
// the Spore-Community decoders. The layouts were checked against every
// creation PNG in the original game's packages.

inline constexpr std::uint32_t kCreationSide = 128;

// The hidden bit stream: one bit for every color byte but one.
inline constexpr std::size_t kHiddenBits = kCreationSide * kCreationSide * 4 - 1;
inline constexpr std::size_t kHiddenBytes = (kHiddenBits + 7) / 8;

// Returns the kHiddenBits bits hidden in a 128x128 RGBA image, packed into
// kHiddenBytes bytes from each byte's lowest bit up; the last byte's top bit
// is 0. Throws std::invalid_argument if `rgba` is not 128 * 128 * 4 bytes.
std::vector<std::uint8_t> extract_hidden_bits(std::span<const std::uint8_t> rgba);

// Hides `bits`, laid out as extract_hidden_bits() returns them, in the image.
// Only the lowest bit of a color byte changes. Throws std::invalid_argument if
// either argument has the wrong size or the last byte's top bit is set.
void embed_hidden_bits(std::span<std::uint8_t> rgba, std::span<const std::uint8_t> bits);

enum class CreationStorage {
  // The data is hidden in the pixels.
  Pixels,
  // The data is in a "spOr" chunk.
  Chunk,
  // The pixels declare more data than they can hold and there is no chunk, so
  // the data is cut off and cannot be read. Two PNGs in the game's packages
  // are like this.
  CutOff,
};

// The "spOr" chunk starts and ends with one of two values. The first is in
// every such PNG in the game's packages. The second is in the two public
// sample PNGs that were downloaded from the game's servers, where four more
// bytes of unknown meaning follow the compressed data.
inline constexpr std::uint32_t kCreationChunkMagic = 0xE6ADC7CE;
inline constexpr std::uint32_t kCreationChunkMagicServer = 0xE6F1A35C;

struct Creation {
  // The 128x128 thumbnail as stored, four bytes a pixel. With Pixels storage
  // write_creation() replaces the lowest bit of its color bytes.
  std::vector<std::uint8_t> rgba;
  CreationStorage storage = CreationStorage::Pixels;
  // The creation's data, decompressed. Empty with CutOff storage.
  std::vector<std::uint8_t> data;
  // With Chunk storage only: the chunk's magic value, the bytes between the
  // compressed data and the chunk's trailer, and the chunk's checksum field
  // (see PngChunk::checksum; the rule behind the game's value is not known, so
  // a chunk made from scratch has no right value to put there).
  std::uint32_t chunk_magic = kCreationChunkMagic;
  std::vector<std::uint8_t> chunk_extra;
  std::uint32_t chunk_checksum = 0;
  bool operator==(const Creation&) const = default;
};

// The most compressed data the pixels hold.
inline constexpr std::size_t kHiddenCapacity = kHiddenBits / 8 - 20;
// The most decompressed data read_creation() accepts.
inline constexpr std::size_t kCreationMaxData = 64 * 1024 * 1024;

// Reads the creation a PNG carries. Returns nothing if the image is not
// 128x128 or carries no creation data. Throws FormatError if it carries
// creation data that is malformed: it does not decompress, a checksum or
// length is wrong, or something follows it that write_creation() would not
// reproduce.
//
// The compressed bytes are not kept: write_creation() compresses the data
// again with zlib_deflate(). That gives the original bytes back for files the
// game wrote, which is every file in its packages. A file made by another
// tool with other zlib settings reads the same but is written back with
// different, equally valid, compressed bytes.
std::optional<Creation> read_creation(const PngImage& image);

// Builds the PNG image for a creation. Throws std::invalid_argument if the
// creation is inconsistent (wrong image size, data with CutOff storage, chunk
// fields without Chunk storage, an unknown chunk magic) and std::length_error
// if the data does not fit the storage.
PngImage write_creation(const Creation& creation);

}  // namespace spode::formats
