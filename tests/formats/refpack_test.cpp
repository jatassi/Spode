#include "spode/formats/refpack.hpp"

#include <cstdint>
#include <stdexcept>
#include <string_view>
#include <vector>

#include "check.hpp"
#include "spode/formats/format_error.hpp"

using spode::formats::FormatError;
using spode::formats::refpack_compress;
using spode::formats::refpack_decompress;
using Bytes = std::vector<std::uint8_t>;

namespace {

Bytes text(std::string_view s) { return Bytes(s.begin(), s.end()); }

// Deterministic bytes drawn from the first `alphabet` byte values.
Bytes noise(std::size_t size, std::uint32_t seed, unsigned alphabet = 256) {
  Bytes out(size);
  for (auto& byte : out) {
    seed = seed * 1664525u + 1013904223u;
    byte = static_cast<std::uint8_t>((seed >> 24) % alphabet);
  }
  return out;
}

// Hand-assembled streams, one for each command form.
void test_decompress_known_streams() {
  // Stop command carrying three literals.
  CHECK(refpack_decompress(Bytes{0x10, 0xFB, 0, 0, 3, 0xFF, 'a', 'b', 'c'}) == text("abc"));
  // Empty data.
  CHECK(refpack_decompress(Bytes{0x10, 0xFB, 0, 0, 0, 0xFC}).empty());
  // Literal block of 4, then stop.
  CHECK(refpack_decompress(Bytes{0x10, 0xFB, 0, 0, 4, 0xE0, 'a', 'b', 'c', 'd', 0xFC}) == text("abcd"));
  // 2-byte copy: 2 literals, then length 5 from offset 1, which overlaps itself.
  CHECK(refpack_decompress(Bytes{0x10, 0xFB, 0, 0, 7, 0x0A, 0x00, 'x', 'y', 0xFC}) == text("xyyyyyy"));
  // 2-byte copy after a literal block: length 3 from offset 4.
  CHECK(refpack_decompress(Bytes{0x10, 0xFB, 0, 0, 7, 0xE0, 'a', 'b', 'c', 'd', 0x00, 0x03, 0xFC}) ==
        text("abcdabc"));
  // 3-byte copy: 3 literals, then length 6 from offset 3.
  CHECK(refpack_decompress(Bytes{0x10, 0xFB, 0, 0, 9, 0x82, 0xC0, 0x02, 'a', 'b', 'c', 0xFC}) ==
        text("abcabcabc"));
  // 4-byte copy: 2 literals, then length 5 from offset 2.
  CHECK(refpack_decompress(Bytes{0x10, 0xFB, 0, 0, 7, 0xC2, 0x00, 0x01, 0x00, 'a', 'b', 0xFC}) ==
        text("abababa"));
  // Bytes after the stop command are ignored.
  CHECK(refpack_decompress(Bytes{0x10, 0xFB, 0, 0, 1, 0xFD, 'a', 0x99, 0x99}) == text("a"));
  // A stop command is not required once the data is complete, and bytes after that are ignored.
  CHECK(refpack_decompress(Bytes{0x10, 0xFB, 0, 0, 4, 0xE0, 'a', 'b', 'c', 'd'}) == text("abcd"));
  CHECK(refpack_decompress(Bytes{0x10, 0xFB, 0, 0, 4, 0xE0, 'a', 'b', 'c', 'd', 0x99}) == text("abcd"));
  // Header variants: 4-byte size, a leading compressed-size field, and the 0x40 flag.
  CHECK(refpack_decompress(Bytes{0x90, 0xFB, 0, 0, 0, 1, 0xFD, 'a'}) == text("a"));
  CHECK(refpack_decompress(Bytes{0x11, 0xFB, 0, 0, 7, 0, 0, 1, 0xFD, 'a'}) == text("a"));
  CHECK(refpack_decompress(Bytes{0x50, 0xFB, 0, 0, 1, 0xFD, 'a'}) == text("a"));
}

void test_decompress_rejects_malformed_streams() {
  CHECK_THROWS(refpack_decompress(Bytes{}), FormatError);
  CHECK_THROWS(refpack_decompress(Bytes{0x10}), FormatError);
  CHECK_THROWS(refpack_decompress(Bytes{0x10, 0xFA, 0, 0, 0, 0xFC}), FormatError);  // wrong magic
  CHECK_THROWS(refpack_decompress(Bytes{0x20, 0xFB, 0, 0, 0, 0xFC}), FormatError);  // wrong flags
  CHECK_THROWS(refpack_decompress(Bytes{0x30, 0xFB, 0, 0, 0, 0xFC}), FormatError);  // wrong flags
  CHECK_THROWS(refpack_decompress(Bytes{0x10, 0xFB, 0, 0}), FormatError);           // size cut short
  CHECK_THROWS(refpack_decompress(Bytes{0x10, 0xFB, 0, 0, 1}), FormatError);        // no commands
  CHECK_THROWS(refpack_decompress(Bytes{0x10, 0xFB, 0, 0, 3, 0xFF, 'a'}), FormatError);  // literals cut short
  CHECK_THROWS(refpack_decompress(Bytes{0x10, 0xFB, 0, 0, 5, 0x08}), FormatError);  // command cut short
  // A copy from before the start of the data.
  CHECK_THROWS(refpack_decompress(Bytes{0x10, 0xFB, 0, 0, 4, 0x01, 0x01, 'a', 0xFC}), FormatError);
  // More data than declared, and less.
  CHECK_THROWS(refpack_decompress(Bytes{0x10, 0xFB, 0, 0, 2, 0xFF, 'a', 'b', 'c'}), FormatError);
  CHECK_THROWS(refpack_decompress(Bytes{0x10, 0xFB, 0, 0, 4, 0xFF, 'a', 'b', 'c'}), FormatError);
  // A stop command before the data is complete, with more commands after it.
  CHECK_THROWS(refpack_decompress(Bytes{0x10, 0xFB, 0, 0, 2, 0xFD, 'a', 0xFD, 'b'}), FormatError);
  // A declared size no stream this short could produce.
  CHECK_THROWS(refpack_decompress(Bytes{0x90, 0xFB, 0xFF, 0xFF, 0xFF, 0xFF, 0xFC}), FormatError);
}

// Compresses, checks the stream decompresses back, and returns the stream.
Bytes round_trip(const Bytes& data) {
  const Bytes packed = refpack_compress(data);
  CHECK(refpack_decompress(packed) == data);
  return packed;
}

void test_compress_round_trips() {
  CHECK(round_trip({}) == (Bytes{0x10, 0xFB, 0, 0, 0, 0xFC}));
  CHECK(round_trip(text("abc")) == (Bytes{0x10, 0xFB, 0, 0, 3, 0xFF, 'a', 'b', 'c'}));
  for (std::size_t size = 1; size < 300; ++size) {
    round_trip(noise(size, 7));              // literal runs of every length
    round_trip(noise(size, 11, 2));          // many short matches
    round_trip(Bytes(size, std::uint8_t{'z'}));  // overlapping copies
  }
  round_trip(noise(200000, 3, 4));
  // Text-like data must actually shrink.
  CHECK(round_trip(noise(50000, 5, 3)).size() < 25000);
  // One long run exercises the longest copies.
  CHECK(round_trip(Bytes(100000, std::uint8_t{0})).size() < 500);

  // `distance` bytes of noise, then either a repeat of its first `length`
  // bytes or fresh noise, to reach each copy form and its limits.
  const auto sample = [](std::size_t distance, std::size_t length, bool repeat) {
    Bytes data = noise(distance, 13);
    const Bytes fresh = noise(length + 50, 17);
    if (repeat) data.insert(data.end(), data.begin(), data.begin() + length);
    data.insert(data.end(), fresh.begin(), fresh.end() - (repeat ? length : 0));
    return data;
  };
  for (const std::size_t distance : {1024u, 1025u, 16384u, 16385u, 131072u, 131073u}) {
    for (const std::size_t length : {3u, 4u, 5u, 10u, 11u, 67u, 68u, 1024u}) {
      const std::size_t with_repeat = round_trip(sample(distance, length, true)).size();
      const std::size_t without = round_trip(sample(distance, length, false)).size();
      // Within reach, a repeat must be found and cost about one command.
      if (distance <= 131072 && length >= 10) CHECK(with_repeat + length <= without + 8);
      // Out of reach, it must not be used.
      if (distance > 131072) CHECK(with_repeat + 8 > without);
    }
  }

  CHECK_THROWS(refpack_compress(Bytes(spode::formats::kRefPackMaxInput + 1)), std::length_error);
}

}  // namespace

int main() {
  test_decompress_known_streams();
  test_decompress_rejects_malformed_streams();
  test_compress_round_trips();
  return check_result();
}
