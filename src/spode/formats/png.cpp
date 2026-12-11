#include "spode/formats/png.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <stdexcept>
#include <string_view>

#include "spode/formats/format_error.hpp"
#include "spode/formats/zlib_stream.hpp"

namespace spode::formats {
namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::uint8_t kSignature[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
// Bit depth 8, color type 6 (RGBA), compression 0, filter method 0, not interlaced.
constexpr std::uint8_t kSupportedHeader[5] = {8, 6, 0, 0, 0};
constexpr std::size_t kPixel = 4;
constexpr std::size_t kImageDataChunk = 8192;
constexpr int kFilters = 5;

std::uint32_t big32(std::span<const std::uint8_t> bytes, std::size_t at) {
  return std::uint32_t{bytes[at]} << 24 | std::uint32_t{bytes[at + 1]} << 16 | std::uint32_t{bytes[at + 2]} << 8 | bytes[at + 3];
}

void put_big32(Bytes& out, std::uint32_t value) {
  for (int shift = 24; shift >= 0; shift -= 8) out.push_back(static_cast<std::uint8_t>(value >> shift));
}

bool is(const PngChunk& chunk, std::string_view type) { return std::string_view(chunk.type.data(), 4) == type; }

// Splits the file after its signature into chunks.
std::vector<PngChunk> read_chunks(std::span<const std::uint8_t> file) {
  std::vector<PngChunk> chunks;
  std::size_t at = sizeof kSignature;
  while (at < file.size()) {
    if (file.size() - at < 12) throw FormatError("png: the file ends inside a chunk");
    const std::uint32_t size = big32(file, at);
    if (size > file.size() - at - 12) throw FormatError("png: the file ends inside a chunk");
    PngChunk chunk;
    std::copy_n(file.begin() + at + 4, 4, chunk.type.begin());
    chunk.data.assign(file.begin() + at + 8, file.begin() + at + 8 + size);
    chunk.checksum = big32(file, at + 8 + size);
    chunks.push_back(std::move(chunk));
    at += 12 + size;
  }
  return chunks;
}

void write_chunk(Bytes& out, const PngChunk& chunk) {
  put_big32(out, static_cast<std::uint32_t>(chunk.data.size()));
  out.insert(out.end(), chunk.type.begin(), chunk.type.end());
  out.insert(out.end(), chunk.data.begin(), chunk.data.end());
  put_big32(out, chunk.checksum);
}

void write_chunk(Bytes& out, std::string_view type, std::span<const std::uint8_t> data) {
  PngChunk chunk;
  std::copy_n(type.begin(), 4, chunk.type.begin());
  chunk.data.assign(data.begin(), data.end());
  chunk.checksum = png_checksum(chunk.type, chunk.data);
  write_chunk(out, chunk);
}

// The Paeth predictor: whichever of left, above and upper-left is nearest to left + above - upper-left.
std::uint8_t paeth(int left, int above, int upper_left) {
  const int to_left = std::abs(above - upper_left), to_above = std::abs(left - upper_left);
  const int to_upper_left = std::abs(left + above - 2 * upper_left);
  if (to_left <= to_above && to_left <= to_upper_left) return static_cast<std::uint8_t>(left);
  return static_cast<std::uint8_t>(to_above <= to_upper_left ? above : upper_left);
}

// What a filter predicts for byte `i` of `row`, given the row above it.
std::uint8_t predict(int filter, std::span<const std::uint8_t> row, std::span<const std::uint8_t> above, std::size_t i) {
  const int left = i >= kPixel ? row[i - kPixel] : 0, up = above[i], upper_left = i >= kPixel ? above[i - kPixel] : 0;
  switch (filter) {
    case 1: return static_cast<std::uint8_t>(left);
    case 2: return static_cast<std::uint8_t>(up);
    case 3: return static_cast<std::uint8_t>((left + up) / 2);
    case 4: return paeth(left, up, upper_left);
    default: return 0;
  }
}

void check_size(const PngImage& image, const char* problem) {
  if (image.width == 0 || image.height == 0 || image.width > kPngMaxSide || image.height > kPngMaxSide) throw FormatError(problem);
}

}  // namespace

std::uint32_t png_checksum(const std::array<char, 4>& type, std::span<const std::uint8_t> data) {
  const std::uint8_t name[4] = {static_cast<std::uint8_t>(type[0]), static_cast<std::uint8_t>(type[1]),
                                static_cast<std::uint8_t>(type[2]), static_cast<std::uint8_t>(type[3])};
  return crc32(crc32(0, name), data);
}

PngImage read_png(std::span<const std::uint8_t> file) {
  if (file.size() < sizeof kSignature || !std::equal(std::begin(kSignature), std::end(kSignature), file.begin())) {
    throw FormatError("png: the file does not start with the PNG signature");
  }
  const std::vector<PngChunk> chunks = read_chunks(file);
  if (chunks.empty() || !is(chunks[0], "IHDR") || chunks[0].data.size() != 13) throw FormatError("png: the header chunk is missing");
  PngImage image;
  image.width = big32(chunks[0].data, 0);
  image.height = big32(chunks[0].data, 4);
  check_size(image, "png: the image is empty or too large");
  if (!std::equal(std::begin(kSupportedHeader), std::end(kSupportedHeader), chunks[0].data.begin() + 8)) {
    throw FormatError("png: only 8-bit RGBA images that are not interlaced are supported");
  }

  Bytes compressed;
  std::size_t next = 1;
  for (; next < chunks.size() && is(chunks[next], "IDAT"); ++next) {
    compressed.insert(compressed.end(), chunks[next].data.begin(), chunks[next].data.end());
  }
  if (next == chunks.size() || !is(chunks[next], "IEND") || !chunks[next].data.empty()) {
    throw FormatError("png: only header, image data and end chunks are supported before the end");
  }
  for (std::size_t i = 0; i <= next; ++i) {
    if (chunks[i].checksum != png_checksum(chunks[i].type, chunks[i].data)) throw FormatError("png: a chunk's checksum is wrong");
  }
  image.trailing.assign(chunks.begin() + static_cast<std::ptrdiff_t>(next) + 1, chunks.end());

  const std::size_t stride = image.width * kPixel, filtered_size = (stride + 1) * image.height;
  std::size_t consumed = 0;
  const Bytes filtered = zlib_inflate(compressed, filtered_size, &consumed);
  if (filtered.size() != filtered_size || consumed != compressed.size()) throw FormatError("png: the image data has the wrong size");
  image.rgba.resize(stride * image.height);
  const Bytes blank(stride, 0);
  for (std::size_t y = 0; y < image.height; ++y) {
    const std::uint8_t filter = filtered[y * (stride + 1)];
    if (filter >= kFilters) throw FormatError("png: a row has an unknown filter");
    const std::span<std::uint8_t> row = std::span(image.rgba).subspan(y * stride, stride);
    const std::span<const std::uint8_t> above = y == 0 ? std::span<const std::uint8_t>(blank) : std::span<const std::uint8_t>(image.rgba).subspan((y - 1) * stride, stride);
    for (std::size_t i = 0; i < stride; ++i) {
      row[i] = static_cast<std::uint8_t>(filtered[y * (stride + 1) + 1 + i] + predict(filter, row, above, i));
    }
  }
  return image;
}

std::vector<std::uint8_t> write_png(const PngImage& image) {
  try {
    check_size(image, "");
  } catch (const FormatError&) {
    throw std::invalid_argument("png: the image is empty or too large");
  }
  const std::size_t stride = image.width * kPixel;
  if (image.rgba.size() != stride * image.height) throw std::invalid_argument("png: the pixel data does not match the image size");

  Bytes filtered;
  filtered.reserve((stride + 1) * image.height);
  const Bytes blank(stride, 0);
  Bytes candidate(stride), best(stride);
  for (std::size_t y = 0; y < image.height; ++y) {
    const std::span<const std::uint8_t> row = std::span(image.rgba).subspan(y * stride, stride);
    const std::span<const std::uint8_t> above = y == 0 ? std::span<const std::uint8_t>(blank) : std::span(image.rgba).subspan((y - 1) * stride, stride);
    // Try the filters in order and keep the first with the smallest sum, each byte counted as a signed value's size.
    std::uint64_t best_sum = 0;
    int best_filter = 0;
    for (int filter = 0; filter < kFilters; ++filter) {
      std::uint64_t sum = 0;
      for (std::size_t i = 0; i < stride; ++i) {
        candidate[i] = static_cast<std::uint8_t>(row[i] - predict(filter, row, above, i));
        sum += candidate[i] < 128 ? candidate[i] : 256u - candidate[i];
      }
      if (filter == 0 || sum < best_sum) {
        best_sum = sum;
        best_filter = filter;
        best.swap(candidate);
      }
    }
    filtered.push_back(static_cast<std::uint8_t>(best_filter));
    filtered.insert(filtered.end(), best.begin(), best.end());
  }

  Bytes out(std::begin(kSignature), std::end(kSignature));
  Bytes header;
  put_big32(header, image.width);
  put_big32(header, image.height);
  header.insert(header.end(), std::begin(kSupportedHeader), std::end(kSupportedHeader));
  write_chunk(out, "IHDR", header);
  const Bytes compressed = zlib_deflate(filtered);
  for (std::size_t at = 0; at < compressed.size(); at += kImageDataChunk) {
    write_chunk(out, "IDAT", std::span(compressed).subspan(at, std::min(kImageDataChunk, compressed.size() - at)));
  }
  write_chunk(out, "IEND", {});
  for (const PngChunk& chunk : image.trailing) write_chunk(out, chunk);
  return out;
}

}  // namespace spode::formats
