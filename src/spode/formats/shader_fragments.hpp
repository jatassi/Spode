#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "spode/formats/shader_package.hpp"

namespace spode::formats {

// A shader fragments file (.smt, group kSmtShaderFragmentsGroup) holds the
// pieces of HLSL source that shader builders assemble shaders from: a fixed
// number of vertex fragments, then of pixel fragments. A slot that is not in
// use has kFragmentDefined clear. Integers are big-endian.
//
// The layout and field names follow SporeModder FX (GPL-3.0), and few of the
// fields' meanings have been checked against the game: this reader's promise
// is only that write_shader_fragments() reproduces a file byte for byte.

inline constexpr std::uint32_t kFragmentDefined = 0x1;
inline constexpr std::uint32_t kFragmentHasName = 0x2;

// A uniform that a fragment declares, with the text of its declaration.
struct FragmentUniform {
  std::string declaration;  // such as "float4x4 modelToClip"
  ShaderUniform uniform;
  bool operator==(const FragmentUniform&) const = default;
};

// What vertex and pixel fragments have in common.
struct FragmentCode {
  std::uint32_t input = 0;
  std::uint32_t output = 0;
  std::uint8_t register_count = 0;
  std::uint32_t flags = 0;
  std::string main_code;
  std::string declare_code;
  std::vector<FragmentUniform> uniforms;
  // In the file only if flags has kFragmentHasName.
  std::string name;
  bool operator==(const FragmentCode&) const = default;
};

struct VertexFragment : FragmentCode {
  std::uint8_t output_texcoord_count = 0;
  std::uint8_t texcoord_size = 0;
  bool operator==(const VertexFragment&) const = default;
};

struct PixelFragment : FragmentCode {
  std::uint8_t sampler_count = 0;
  // A texture the fragment samples, as a resource's instance and group IDs.
  std::uint32_t texture_instance = 0;
  std::uint32_t texture_group = 0;
  std::uint32_t min_filter = 0;
  std::uint32_t mag_filter = 0;
  std::uint32_t mip_filter = 0;
  std::uint32_t texture_address_count = 0;
  // The game's files have leftover memory in the addresses past the count,
  // so all three are kept as found.
  std::array<std::uint32_t, 3> texture_addresses{};
  bool operator==(const PixelFragment&) const = default;
};

// The game's files hold 255 vertex fragments and 256 pixel fragments.
// SporeModder FX reads 255 of each and leaves the last pixel slot unread.
inline constexpr std::size_t kVertexFragmentCount = 255;
inline constexpr std::size_t kPixelFragmentCount = 256;
inline constexpr std::uint32_t kShaderFragmentsVersion = 1;

struct ShaderFragments {
  // Exactly kVertexFragmentCount and kPixelFragmentCount once read.
  std::vector<VertexFragment> vertex_fragments;
  std::vector<PixelFragment> pixel_fragments;
  bool operator==(const ShaderFragments&) const = default;
};

// Reads a shader fragments file. Throws FormatError if the version is not 1
// (the only one in the game's files), if the file is truncated, or if bytes
// follow the last fragment.
ShaderFragments read_shader_fragments(std::span<const std::uint8_t> file);

// Writes a shader fragments file. Throws std::invalid_argument if it cannot
// be represented: the wrong number of fragments, or a fragment whose name is
// not empty without kFragmentHasName.
std::vector<std::uint8_t> write_shader_fragments(const ShaderFragments& fragments);

}  // namespace spode::formats
