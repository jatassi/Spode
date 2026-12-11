#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "spode/formats/format_error.hpp"
#include "spode/formats/shader_package.hpp"

// Byte-level helpers shared by the readers and writers of the .smt formats.
// Integers in those files are big-endian, and a string is a 32-bit length
// followed by that many bytes.
namespace spode::formats::smt {

class Reader {
 public:
  // `what` starts every error message, such as "shader package".
  Reader(std::span<const std::uint8_t> bytes, const char* what) : bytes_(bytes), what_(what) {}
  std::size_t left() const { return bytes_.size() - at_; }
  std::span<const std::uint8_t> take(std::size_t count) {
    if (count > left()) fail("the file ends early");
    at_ += count;
    return bytes_.subspan(at_ - count, count);
  }
  std::uint8_t u8() { return take(1)[0]; }
  std::uint16_t u16() { return static_cast<std::uint16_t>(big(2)); }
  std::uint32_t u32() { return big(4); }
  std::vector<std::uint8_t> bytes() {
    const auto found = take(u32());
    return {found.begin(), found.end()};
  }
  std::string string() {
    const auto found = take(u32());
    return {found.begin(), found.end()};
  }
  // A count of records that take at least `smallest` bytes each. Refusing a
  // count the rest of the file cannot hold keeps a damaged file from asking
  // for a huge allocation.
  std::uint32_t count(std::size_t smallest) {
    const std::uint32_t value = u32();
    if (value > left() / smallest) fail("the file ends early");
    return value;
  }
  void expect_end() {
    if (left() != 0) fail("there are bytes after the end");
  }
  [[noreturn]] void fail(const char* problem) const { throw FormatError(std::string(what_) + ": " + problem); }

 private:
  std::uint32_t big(std::size_t width) {
    std::uint32_t value = 0;
    for (const std::uint8_t byte : take(width)) value = (value << 8) | byte;
    return value;
  }
  std::span<const std::uint8_t> bytes_;
  const char* what_;
  std::size_t at_ = 0;
};

using Bytes = std::vector<std::uint8_t>;

inline void put_u8(Bytes& out, std::uint8_t value) { out.push_back(value); }
inline void put_u16(Bytes& out, std::uint16_t value) {
  out.push_back(static_cast<std::uint8_t>(value >> 8));
  out.push_back(static_cast<std::uint8_t>(value));
}
inline void put_u32(Bytes& out, std::uint32_t value) {
  put_u16(out, static_cast<std::uint16_t>(value >> 16));
  put_u16(out, static_cast<std::uint16_t>(value));
}
// For a count or a length, which the formats hold in 32 bits.
inline void put_size(Bytes& out, std::size_t size) {
  if (size > std::numeric_limits<std::uint32_t>::max()) throw std::invalid_argument("smt: too long for a 32-bit length");
  put_u32(out, static_cast<std::uint32_t>(size));
}
template <typename Range>
void put_sized(Bytes& out, const Range& range) {
  put_size(out, range.size());
  out.insert(out.end(), range.begin(), range.end());
}

inline constexpr std::size_t kUniformSize = 12;
inline ShaderUniform get_uniform(Reader& in) {
  ShaderUniform u;
  u.data_index = in.u16();
  u.unknown = in.u16();
  u.register_size = in.u16();
  u.register_index = in.u16();
  u.flags = in.u32();
  return u;
}
inline void put_uniform(Bytes& out, const ShaderUniform& u) {
  put_u16(out, u.data_index);
  put_u16(out, u.unknown);
  put_u16(out, u.register_size);
  put_u16(out, u.register_index);
  put_u32(out, u.flags);
}

}  // namespace spode::formats::smt
