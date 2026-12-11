#pragma once

#include <cstdint>
#include <string_view>

namespace spode::formats {

// The 32-bit ID Spore derives from a resource, type or property name: FNV-1
// over the name's bytes, with ASCII letters lowered first so that names
// compare without regard to case. Bytes outside ASCII are hashed as they are.
constexpr std::uint32_t hash_name(std::string_view name) noexcept {
  std::uint32_t hash = 0x811C9DC5u;
  for (const char c : name) {
    auto byte = static_cast<unsigned char>(c);
    if (byte >= 'A' && byte <= 'Z') {
      byte = static_cast<unsigned char>(byte - 'A' + 'a');
    }
    hash = (hash * 0x01000193u) ^ byte;
  }
  return hash;
}

}  // namespace spode::formats
