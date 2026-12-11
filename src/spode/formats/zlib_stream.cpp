#include "spode/formats/zlib_stream.hpp"

#include <zlib.h>

#include <algorithm>
#include <limits>
#include <stdexcept>

#include "spode/formats/format_error.hpp"

namespace spode::formats {
namespace {

uInt checked_size(std::size_t size) {
  if (size > std::numeric_limits<uInt>::max()) throw std::length_error("zlib: the data is too large");
  return static_cast<uInt>(size);
}

}  // namespace

std::vector<std::uint8_t> zlib_deflate(std::span<const std::uint8_t> data) {
  z_stream z{};
  if (deflateInit2(&z, 6, Z_DEFLATED, 15, 8, Z_FILTERED) != Z_OK) throw std::runtime_error("zlib: cannot start compressing");
  std::vector<std::uint8_t> out(deflateBound(&z, static_cast<uLong>(checked_size(data.size()))));
  z.next_in = const_cast<Bytef*>(data.data());
  z.avail_in = checked_size(data.size());
  z.next_out = out.data();
  z.avail_out = checked_size(out.size());
  const int result = deflate(&z, Z_FINISH);
  out.resize(out.size() - z.avail_out);
  deflateEnd(&z);
  if (result != Z_STREAM_END) throw std::runtime_error("zlib: compressing failed");
  return out;
}

std::vector<std::uint8_t> zlib_inflate(std::span<const std::uint8_t> stream, std::size_t max_size, std::size_t* consumed) {
  z_stream z{};
  if (inflateInit(&z) != Z_OK) throw std::runtime_error("zlib: cannot start decompressing");
  z.next_in = const_cast<Bytef*>(stream.data());
  z.avail_in = checked_size(stream.size());
  std::vector<std::uint8_t> out;
  std::uint8_t block[16384];
  int result = Z_OK;
  while (result == Z_OK) {
    z.next_out = block;
    z.avail_out = sizeof block;
    result = inflate(&z, Z_NO_FLUSH);
    const std::size_t produced = sizeof block - z.avail_out;
    if (produced > max_size - out.size()) result = Z_MEM_ERROR;
    else out.insert(out.end(), block, block + produced);
    // No progress with input used up means the stream ends early.
    if (result == Z_OK && produced == 0 && z.avail_in == 0) result = Z_BUF_ERROR;
  }
  const std::size_t used = stream.size() - z.avail_in;
  inflateEnd(&z);
  if (result == Z_MEM_ERROR) throw FormatError("zlib: the stream holds more data than expected");
  if (result != Z_STREAM_END) throw FormatError("zlib: the stream is malformed or ends early");
  if (consumed != nullptr) *consumed = used;
  return out;
}

std::uint32_t crc32(std::uint32_t crc, std::span<const std::uint8_t> data) {
  // zlib returns the starting value, not `crc`, when it is given no buffer.
  if (data.empty()) return crc;
  return static_cast<std::uint32_t>(::crc32(crc, data.data(), checked_size(data.size())));
}

}  // namespace spode::formats
