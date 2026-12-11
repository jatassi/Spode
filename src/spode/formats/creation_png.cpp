#include "spode/formats/creation_png.hpp"

#include <algorithm>
#include <stdexcept>
#include <string_view>

#include "spode/formats/format_error.hpp"
#include "spode/formats/zlib_stream.hpp"

namespace spode::formats {
namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kImageBytes = kCreationSide * kCreationSide * 4;
// The hidden stream is: this value, the compressed size, the compressed data,
// this value again, a CRC-64 of the compressed data, then zeros to the end.
constexpr std::uint32_t kPixelMagic = 0x02450D16;
// The order the color bytes are visited in: a 16-bit shift register that
// starts at this value and is XORed with it whenever a 1 is shifted out. It
// reaches every position but 0 once before it returns to the start.
constexpr std::uint32_t kWalkStart = 0xB400;
constexpr std::uint32_t kHashStart = 0x811C9DC5, kHashPrime = 0x01000193;
constexpr std::string_view kChunkType = "spOr";

// Calls visit(byte, key) for each hidden bit in order: `byte` is the color
// byte that holds the bit, and `key` is the hash bit it is XORed with. The
// positions count bytes in blue, green, red, alpha order, so they are mapped
// to the RGBA order of the image. The hash takes in a byte's top five bits,
// which hiding a bit does not change.
template <typename Byte, typename Visit>
void walk(std::span<Byte> rgba, Visit visit) {
  constexpr std::size_t kToRgba[4] = {2, 1, 0, 3};
  std::uint32_t position = kWalkStart, hash = kHashStart;
  do {
    Byte& byte = rgba[(position & ~std::uint32_t{3}) | kToRgba[position & 3]];
    hash = (hash * kHashPrime) ^ ((position & 7) | (byte & 0xF8u));
    visit(byte, static_cast<std::uint8_t>((hash >> 15) & 1));
    position = (position >> 1) ^ ((position & 1) != 0 ? kWalkStart : 0);
  } while (position != kWalkStart);
}

std::uint32_t little32(std::span<const std::uint8_t> bytes, std::size_t at) {
  return bytes[at] | std::uint32_t{bytes[at + 1]} << 8 | std::uint32_t{bytes[at + 2]} << 16 | std::uint32_t{bytes[at + 3]} << 24;
}

void put_little(Bytes& out, std::size_t width, std::uint64_t value) {
  for (std::size_t i = 0; i < width; ++i) out.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
}

// CRC-64 with the ECMA-182 polynomial, starting from all ones, highest bit first, with no final XOR.
std::uint64_t crc64(std::span<const std::uint8_t> data) {
  std::uint64_t crc = ~std::uint64_t{0};
  for (const std::uint8_t byte : data) {
    crc ^= std::uint64_t{byte} << 56;
    for (int bit = 0; bit < 8; ++bit) crc = (crc >> 63) != 0 ? (crc << 1) ^ 0x42F0E1EBA9EA3693u : crc << 1;
  }
  return crc;
}

bool is_chunk(const PngChunk& chunk) { return std::string_view(chunk.type.data(), 4) == kChunkType; }

// The chunk is: magic, zero, the compressed data, any extra bytes, the size of those two together, magic.
void read_chunk(const PngChunk& chunk, Creation& creation) {
  const std::span<const std::uint8_t> data = chunk.data;
  if (data.size() < 16) throw FormatError("creation: the spOr chunk is too short");
  creation.chunk_magic = little32(data, 0);
  if (creation.chunk_magic != kCreationChunkMagic && creation.chunk_magic != kCreationChunkMagicServer) {
    throw FormatError("creation: the spOr chunk starts with an unknown value");
  }
  const std::span<const std::uint8_t> body = data.subspan(8, data.size() - 16);
  if (little32(data, 4) != 0 || little32(data, data.size() - 8) != body.size() || little32(data, data.size() - 4) != creation.chunk_magic) {
    throw FormatError("creation: the spOr chunk's header and trailer do not agree");
  }
  std::size_t consumed = 0;
  creation.data = zlib_inflate(body, kCreationMaxData, &consumed);
  creation.chunk_extra.assign(body.begin() + static_cast<std::ptrdiff_t>(consumed), body.end());
  creation.chunk_checksum = chunk.checksum;
}

}  // namespace

std::vector<std::uint8_t> extract_hidden_bits(std::span<const std::uint8_t> rgba) {
  if (rgba.size() != kImageBytes) throw std::invalid_argument("creation: the image is not 128x128 RGBA");
  Bytes bits(kHiddenBytes, 0);
  std::size_t i = 0;
  walk(rgba, [&](const std::uint8_t& byte, std::uint8_t key) {
    bits[i / 8] |= static_cast<std::uint8_t>(((byte & 1) ^ key) << (i % 8));
    ++i;
  });
  return bits;
}

void embed_hidden_bits(std::span<std::uint8_t> rgba, std::span<const std::uint8_t> bits) {
  if (rgba.size() != kImageBytes) throw std::invalid_argument("creation: the image is not 128x128 RGBA");
  if (bits.size() != kHiddenBytes || (bits.back() & 0x80) != 0) throw std::invalid_argument("creation: the hidden bits have the wrong size");
  std::size_t i = 0;
  walk(rgba, [&](std::uint8_t& byte, std::uint8_t key) {
    byte = static_cast<std::uint8_t>((byte & 0xFE) | (((bits[i / 8] >> (i % 8)) & 1) ^ key));
    ++i;
  });
}

std::optional<Creation> read_creation(const PngImage& image) {
  if (image.width != kCreationSide || image.height != kCreationSide || image.rgba.size() != kImageBytes) return std::nullopt;
  Creation creation;
  creation.rgba = image.rgba;
  if (std::any_of(image.trailing.begin(), image.trailing.end(), is_chunk)) {
    if (image.trailing.size() != 1) throw FormatError("creation: there are other chunks beside the spOr chunk");
    creation.storage = CreationStorage::Chunk;
    read_chunk(image.trailing.front(), creation);
    return creation;
  }
  const Bytes bits = extract_hidden_bits(image.rgba);
  if (little32(bits, 0) != kPixelMagic) return std::nullopt;
  if (!image.trailing.empty()) throw FormatError("creation: there are chunks after the end marker beside hidden data");
  const std::uint32_t size = little32(bits, 4);
  if (size > kHiddenCapacity) {
    creation.storage = CreationStorage::CutOff;
    return creation;
  }
  const std::span<const std::uint8_t> compressed = std::span(bits).subspan(8, size);
  std::size_t consumed = 0;
  creation.data = zlib_inflate(compressed, kCreationMaxData, &consumed);
  if (consumed != size) throw FormatError("creation: the compressed data is shorter than its declared size");
  std::uint64_t checksum = 0;
  for (std::size_t i = 0; i < 8; ++i) checksum |= std::uint64_t{bits[8 + size + 4 + i]} << (8 * i);
  if (little32(bits, 8 + size) != kPixelMagic || checksum != crc64(compressed)) {
    throw FormatError("creation: the hidden data's trailer or checksum is wrong");
  }
  if (std::any_of(bits.begin() + 8 + size + 12, bits.end(), [](std::uint8_t byte) { return byte != 0; })) {
    throw FormatError("creation: there are hidden bits after the data");
  }
  return creation;
}

PngImage write_creation(const Creation& creation) {
  if (creation.rgba.size() != kImageBytes) throw std::invalid_argument("creation: the image is not 128x128 RGBA");
  const bool chunk = creation.storage == CreationStorage::Chunk;
  if (!chunk && (!creation.chunk_extra.empty() || creation.chunk_checksum != 0)) {
    throw std::invalid_argument("creation: chunk fields are set without chunk storage");
  }
  if (creation.storage == CreationStorage::CutOff && !creation.data.empty()) {
    throw std::invalid_argument("creation: cut-off storage cannot hold data");
  }
  PngImage image;
  image.width = image.height = kCreationSide;
  image.rgba = creation.rgba;
  if (creation.storage == CreationStorage::CutOff) return image;

  const Bytes compressed = zlib_deflate(creation.data);
  if (chunk) {
    if (creation.chunk_magic != kCreationChunkMagic && creation.chunk_magic != kCreationChunkMagicServer) {
      throw std::invalid_argument("creation: unknown chunk magic");
    }
    PngChunk out;
    std::copy(kChunkType.begin(), kChunkType.end(), out.type.begin());
    put_little(out.data, 4, creation.chunk_magic);
    put_little(out.data, 4, 0);
    out.data.insert(out.data.end(), compressed.begin(), compressed.end());
    out.data.insert(out.data.end(), creation.chunk_extra.begin(), creation.chunk_extra.end());
    put_little(out.data, 4, compressed.size() + creation.chunk_extra.size());
    put_little(out.data, 4, creation.chunk_magic);
    out.checksum = creation.chunk_checksum;
    image.trailing.push_back(std::move(out));
    return image;
  }
  if (compressed.size() > kHiddenCapacity) throw std::length_error("creation: the data does not fit in the pixels");
  Bytes bits;
  bits.reserve(kHiddenBytes);
  put_little(bits, 4, kPixelMagic);
  put_little(bits, 4, compressed.size());
  bits.insert(bits.end(), compressed.begin(), compressed.end());
  put_little(bits, 4, kPixelMagic);
  put_little(bits, 8, crc64(compressed));
  bits.resize(kHiddenBytes, 0);
  embed_hidden_bits(image.rgba, bits);
  return image;
}

}  // namespace spode::formats
