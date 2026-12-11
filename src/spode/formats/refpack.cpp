#include "spode/formats/refpack.hpp"

#include <algorithm>
#include <stdexcept>

#include "spode/formats/format_error.hpp"

namespace spode::formats {
namespace {

// Limits of the three copy commands, by encoded length in bytes.
constexpr std::size_t kShortMaxOffset = 1024, kShortMaxLength = 10;    // 2 bytes, length 3 and up
constexpr std::size_t kMediumMaxOffset = 16384, kMediumMaxLength = 67; // 3 bytes, length 4 and up
constexpr std::size_t kLongMaxOffset = 131072, kLongMaxLength = 1028;  // 4 bytes, length 5 and up
constexpr std::size_t kMaxLiteralBlock = 112;
// A 4-byte command can produce up to 1028 bytes, so no stream expands by more than this.
constexpr std::size_t kMaxExpansion = kLongMaxLength / 4 + 1;
// How many earlier positions the compressor tries for each match.
constexpr int kChainDepth = 32;

// Header flags. SporeModder FX reads only the flag bytes 0x10 and 0x50 with a
// 3-byte size; the two flags below come from published notes on the RefPack
// format (the Niotso project's RefPack page) and are unconfirmed for Spore.
constexpr std::uint8_t kMagic = 0xFB;
constexpr std::uint8_t kFlagCompressedSize = 0x01;  // a compressed-size field comes first
constexpr std::uint8_t kFlagWideSizes = 0x80;       // size fields are 4 bytes, not 3

bool encodable(std::size_t length, std::size_t offset) {
  return (length >= 3 && offset <= kShortMaxOffset) || (length >= 4 && offset <= kMediumMaxOffset) ||
         length >= 5;
}

}  // namespace

std::vector<std::uint8_t> refpack_decompress(std::span<const std::uint8_t> stream) {
  std::size_t pos = 0;
  const auto need = [&](std::size_t count) {
    if (stream.size() - pos < count) throw FormatError("refpack: the stream ends early");
  };
  need(2);
  const std::uint8_t flags = stream[0];
  if (stream[1] != kMagic || (flags & 0x3E) != 0x10) throw FormatError("refpack: not a RefPack header");
  pos = 2;
  const auto read_size = [&] {
    const std::size_t width = (flags & kFlagWideSizes) ? 4 : 3;
    need(width);
    std::size_t value = 0;
    for (std::size_t i = 0; i < width; ++i) value = (value << 8) | stream[pos++];
    return value;
  };
  if (flags & kFlagCompressedSize) read_size();
  const std::size_t size = read_size();
  if (size / kMaxExpansion > stream.size()) throw FormatError("refpack: the declared size is impossible");

  std::vector<std::uint8_t> out;
  out.reserve(size);
  // Like the tools this format is known from, stop once the data is complete:
  // a stop command is not required, and whatever follows is ignored.
  while (out.size() < size) {
    need(1);
    const std::size_t c = stream[pos++];
    std::size_t literal = 0, length = 0, offset = 0;
    if (c < 0x80) {
      need(1);
      const std::size_t b1 = stream[pos++];
      literal = c & 0x03;
      length = ((c & 0x1C) >> 2) + 3;
      offset = ((c & 0x60) << 3) + b1 + 1;
    } else if (c < 0xC0) {
      need(2);
      const std::size_t b1 = stream[pos++], b2 = stream[pos++];
      literal = b1 >> 6;
      length = (c & 0x3F) + 4;
      offset = ((b1 & 0x3F) << 8) + b2 + 1;
    } else if (c < 0xE0) {
      need(3);
      const std::size_t b1 = stream[pos++], b2 = stream[pos++], b3 = stream[pos++];
      literal = c & 0x03;
      length = ((c & 0x0C) << 6) + b3 + 5;
      offset = ((c & 0x10) << 12) + (b1 << 8) + b2 + 1;
    } else if (c < 0xFC) {
      literal = ((c & 0x1F) << 2) + 4;
    } else {
      literal = c & 0x03;
      if (literal < size - out.size()) throw FormatError("refpack: less data than the declared size");
    }
    need(literal);
    if (size - out.size() < literal + length) throw FormatError("refpack: more data than the declared size");
    out.insert(out.end(), stream.begin() + pos, stream.begin() + pos + literal);
    pos += literal;
    if (length > 0 && offset > out.size()) throw FormatError("refpack: a copy starts before the data");
    // Byte by byte: a copy may overlap the bytes it is producing.
    for (std::size_t i = 0; i < length; ++i) out.push_back(out[out.size() - offset]);
  }
  return out;
}

std::vector<std::uint8_t> refpack_compress(std::span<const std::uint8_t> data) {
  const std::size_t n = data.size();
  if (n > kRefPackMaxInput) throw std::length_error("refpack: the input is too large to compress");
  std::vector<std::uint8_t> out;
  out.reserve(n / 2 + 16);
  const auto put = [&](std::size_t byte) { out.push_back(static_cast<std::uint8_t>(byte)); };
  put(0x10);
  put(kMagic);
  put(n >> 16);
  put(n >> 8);
  put(n);

  // head[h] is the latest position whose next three bytes hash to h, and
  // previous[p] is the position before p with the same hash; -1 ends a chain.
  std::vector<std::int32_t> head(1 << 16, -1), previous(n, -1);
  const auto hash = [&](std::size_t p) {
    return ((data[p] << 8) ^ (data[p + 1] << 4) ^ data[p + 2]) & 0xFFFF;
  };
  const auto remember = [&](std::size_t p) {
    if (p + 3 > n) return;
    previous[p] = head[hash(p)];
    head[hash(p)] = static_cast<std::int32_t>(p);
  };

  std::size_t pos = 0, literal_start = 0;
  // Emits whole literal blocks until at most three literal bytes are pending.
  const auto flush_literals = [&] {
    while (pos - literal_start > 3) {
      const std::size_t count = std::min(kMaxLiteralBlock, (pos - literal_start) & ~std::size_t{3});
      put(0xE0 + (count >> 2) - 1);
      out.insert(out.end(), data.begin() + literal_start, data.begin() + literal_start + count);
      literal_start += count;
    }
  };
  const auto put_pending_literals = [&] {
    out.insert(out.end(), data.begin() + literal_start, data.begin() + pos);
  };

  while (pos < n) {
    std::size_t best_length = 0, best_offset = 0;
    if (pos + 3 <= n) {
      const std::size_t max_length = std::min(n - pos, kLongMaxLength);
      int tries = kChainDepth;
      for (std::int32_t at = head[hash(pos)]; at >= 0 && tries > 0; at = previous[at], --tries) {
        const std::size_t offset = pos - static_cast<std::size_t>(at);
        if (offset > kLongMaxOffset) break;
        std::size_t length = 0;
        while (length < max_length && data[at + length] == data[pos + length]) ++length;
        if (length > best_length && encodable(length, offset)) {
          best_length = length;
          best_offset = offset;
        }
      }
    }
    if (best_length == 0) {
      remember(pos++);
      continue;
    }
    flush_literals();
    const std::size_t run = pos - literal_start, off = best_offset - 1;
    if (best_offset <= kShortMaxOffset && best_length <= kShortMaxLength) {
      put(((off >> 8) << 5) | ((best_length - 3) << 2) | run);
      put(off & 0xFF);
    } else if (best_offset <= kMediumMaxOffset && best_length <= kMediumMaxLength) {
      put(0x80 | (best_length - 4));
      put((run << 6) | (off >> 8));
      put(off & 0xFF);
    } else {
      put(0xC0 | ((off >> 16) << 4) | (((best_length - 5) >> 8) << 2) | run);
      put((off >> 8) & 0xFF);
      put(off & 0xFF);
      put((best_length - 5) & 0xFF);
    }
    put_pending_literals();
    for (std::size_t i = 0; i < best_length; ++i) remember(pos++);
    literal_start = pos;
  }
  flush_literals();
  put(0xFC + (pos - literal_start));
  put_pending_literals();
  return out;
}

}  // namespace spode::formats
