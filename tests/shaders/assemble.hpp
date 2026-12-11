#pragma once

#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <vector>

#include "spode/shaders/d3d9_bytecode.hpp"

// Puts together Direct3D 9 shader bytecode by hand, for tests. Every shader
// the tests use is written in the test: none comes from the game.
namespace assemble {

using spode::shaders::Opcode;
using spode::shaders::RegisterType;
using Tokens = std::vector<std::uint32_t>;

inline constexpr std::uint32_t kEnd = 0x0000FFFF;
inline constexpr std::uint32_t kXyzw = 0xE4;  // the swizzle that changes nothing
inline constexpr std::uint32_t vs(unsigned major, unsigned minor) { return 0xFFFE0000 | (major << 8) | minor; }
inline constexpr std::uint32_t ps(unsigned major, unsigned minor) { return 0xFFFF0000 | (major << 8) | minor; }

// A swizzle from four component numbers (0 is x, 3 is w).
inline constexpr std::uint32_t swizzle(unsigned x, unsigned y, unsigned z, unsigned w) {
  return x | (y << 2) | (z << 4) | (w << 6);
}

inline constexpr std::uint32_t reg(RegisterType type, unsigned number) {
  const auto t = static_cast<std::uint32_t>(type);
  return 0x80000000 | ((t & 0x7) << 28) | ((t & 0x18) << 8) | number;
}
// modifiers: 1 saturate, 2 partial precision, 4 centroid.
inline constexpr std::uint32_t dst(RegisterType type, unsigned number, unsigned mask = 0xF, unsigned modifiers = 0) {
  return reg(type, number) | (mask << 16) | (modifiers << 20);
}
// modifier: 0 none, 1 negate, 11 absolute value, 12 negated absolute value.
inline constexpr std::uint32_t src(RegisterType type, unsigned number, unsigned swz = kXyzw, unsigned modifier = 0) {
  return reg(type, number) | (swz << 16) | (modifier << 24);
}
inline constexpr std::uint32_t kRelative = 1u << 13;  // or this into a source and follow it with the register added

// An instruction: its length is the number of parameter tokens.
inline Tokens op(Opcode opcode, std::initializer_list<std::uint32_t> parameters = {}, unsigned control = 0) {
  Tokens tokens{static_cast<std::uint32_t>(opcode) | (control << 16) | (static_cast<std::uint32_t>(parameters.size()) << 24)};
  tokens.insert(tokens.end(), parameters);
  return tokens;
}
inline std::uint32_t float_bits(float value) {
  std::uint32_t bits;
  std::memcpy(&bits, &value, sizeof bits);
  return bits;
}
inline Tokens def(unsigned number, float x, float y, float z, float w) {
  return op(Opcode::kDef, {dst(RegisterType::kConst, number), float_bits(x), float_bits(y), float_bits(z), float_bits(w)});
}
// usage and index as in spode::shaders::Usage; for a sampler, pass sampler_type (2 for 2D, 3 for cube) instead.
inline Tokens dcl(std::uint32_t destination, unsigned usage, unsigned usage_index = 0, unsigned sampler_type = 0) {
  return op(Opcode::kDcl, {0x80000000 | usage | (usage_index << 16) | (sampler_type << 27), destination});
}

// The bytes of a shader made of a version token and instructions. The end token is added.
inline std::vector<std::uint8_t> shader(std::uint32_t version, std::initializer_list<Tokens> instructions) {
  Tokens all{version};
  for (const Tokens& tokens : instructions) all.insert(all.end(), tokens.begin(), tokens.end());
  all.push_back(kEnd);
  std::vector<std::uint8_t> bytes;
  for (const std::uint32_t token : all) {
    for (int shift = 0; shift < 32; shift += 8) bytes.push_back(static_cast<std::uint8_t>(token >> shift));
  }
  return bytes;
}

}  // namespace assemble
