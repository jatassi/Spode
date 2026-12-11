#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace spode::formats {

// Spore keeps its materials in .smt resources, in one group per kind of file.
// Each group holds one file per shader quality level, with the level (0 to 3
// in the game's packages) as the instance ID.
inline constexpr std::uint32_t kSmtResourceType = 0x0469A3F7;
inline constexpr std::uint32_t kSmtMaterialLinksGroup = 0x40212000;
inline constexpr std::uint32_t kSmtShaderFragmentsGroup = 0x40212002;
inline constexpr std::uint32_t kSmtShaderPackageGroup = 0x40212004;

// A shader package holds every shader the game draws with at one quality
// level, already compiled to Direct3D 9 bytecode. Integers are big-endian;
// the bytecode itself is carried as it is.
//
// The layout follows SporeModder FX (GPL-3.0). The names of fields are its
// names where it has any, and few of their meanings have been checked against
// the game: this reader's promise is only that write_shader_package()
// reproduces a file byte for byte.

// Says where one of the game's shader values goes among a shader's constants.
struct ShaderUniform {
  std::uint16_t data_index = 0;  // which value
  std::uint16_t unknown = 0;
  std::uint16_t register_size = 0;
  std::uint16_t register_index = 0;
  std::uint32_t flags = 0;
  bool operator==(const ShaderUniform&) const = default;
};

// Starts every shader in the first two lists of a package.
struct ShaderHeader {
  std::uint32_t id = 0;
  std::array<std::uint32_t, 3> unknown{};
  // Direct3D version tokens, such as 0xFFFE0300 for vs_3_0.
  std::uint32_t vertex_shader_version = 0;
  std::uint32_t pixel_shader_version = 0;
  std::uint32_t flags = 0;
  // In the file only if flags has kShaderHasName.
  std::string name;
  bool operator==(const ShaderHeader&) const = default;
};
inline constexpr std::uint32_t kShaderHasName = 0x10;

// One vertex and pixel shader pair of a standard shader.
struct StandardShaderEntry {
  std::uint8_t index = 0;  // never 0xFF, which ends the list in the file
  std::vector<std::uint8_t> vertex_bytecode;
  std::vector<std::uint8_t> pixel_bytecode;
  std::vector<ShaderUniform> vertex_uniforms;
  std::vector<ShaderUniform> pixel_uniforms;
  bool operator==(const StandardShaderEntry&) const = default;
};

// A shader written whole, as opposed to one assembled from fragments.
struct StandardShader {
  ShaderHeader header;
  std::vector<StandardShaderEntry> entries;  // in file order
  bool operator==(const StandardShader&) const = default;
};

// One rule of a shader builder: whether to add a fragment, given a check.
struct FragmentSelector {
  std::uint8_t check = 0;
  std::array<std::uint16_t, 3> data{};  // what the check looks at
  std::uint32_t vertex_usage_flags = 0;
  std::uint32_t required_flags = 0;
  std::uint32_t excluded_flags = 0;
  std::uint32_t flags = 0;
  std::uint8_t unknown = 0;
  std::uint8_t fragment_index = 0;
  bool operator==(const FragmentSelector&) const = default;
};

struct ShaderBuilderEntry {
  std::uint8_t index = 0;  // never 0xFF, which ends the list in the file
  std::vector<FragmentSelector> vertex_selectors;
  std::vector<FragmentSelector> pixel_selectors;
  bool operator==(const ShaderBuilderEntry&) const = default;
};

// A shader the game assembles from fragments, by rules.
struct ShaderBuilder {
  ShaderHeader header;
  std::vector<ShaderBuilderEntry> entries;  // in file order
  bool operator==(const ShaderBuilder&) const = default;
};

// The bytecode for one combination of fragments.
struct AssembledShader {
  // The combination: fragment indexes, with zeros after the last.
  std::array<std::uint8_t, 32> fragment_indices{};
  std::vector<std::uint8_t> bytecode;
  struct Uniform {
    ShaderUniform uniform;
    std::uint32_t start_register = 0;
    bool operator==(const Uniform&) const = default;
  };
  // The file holds every `uniform`, then every `start_register`.
  std::vector<Uniform> uniforms;
  std::uint32_t data_flags = 0;
  bool operator==(const AssembledShader&) const = default;
};

inline constexpr std::uint32_t kShaderPackageVersion = 7;

struct ShaderPackage {
  std::vector<StandardShader> standard_shaders;
  std::vector<ShaderBuilder> builders;
  // A field before each list of assembled shaders. SporeModder FX ignores
  // both; they are zero in the game's files.
  std::uint32_t unknown_before_vertex = 0;
  std::vector<AssembledShader> vertex_shaders;
  std::uint32_t unknown_before_pixel = 0;
  std::vector<AssembledShader> pixel_shaders;
  std::string name;
  bool operator==(const ShaderPackage&) const = default;
};

// Reads a shader package. Throws FormatError if the version is not 7 (the only
// one in the game's files; SporeModder FX describes older layouts that could
// not be checked), if the file is truncated, or if bytes follow the name.
ShaderPackage read_shader_package(std::span<const std::uint8_t> file);

// Writes a shader package. Throws std::invalid_argument if it cannot be
// represented: a header whose name is not empty without kShaderHasName, or an
// entry whose index is 0xFF.
std::vector<std::uint8_t> write_shader_package(const ShaderPackage& package);

}  // namespace spode::formats
