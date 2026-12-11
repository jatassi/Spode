#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace spode::formats {

// A material links file (.smt, group kSmtMaterialLinksGroup) lists the game's
// materials. Each has an ID, a number of compiled states and the textures it
// uses. The compiled states themselves, which name the shader a material
// draws with, are in a separate RenderWare resource that this reader does not
// open; SporeModder FX hands them out to the materials in file order, the
// first material taking its state_count states, and so on. Integers are
// big-endian. The layout follows SporeModder FX (GPL-3.0).

struct MaterialTexture {
  std::uint32_t instance = 0;
  std::uint32_t group = 0;
  bool operator==(const MaterialTexture&) const = default;
};

struct MaterialLink {
  std::uint32_t id = 0;  // never 0xFFFFFFFF, which ends the list in the file
  std::uint8_t state_count = 0;
  std::vector<MaterialTexture> textures;  // at most 255
  bool operator==(const MaterialLink&) const = default;
};

inline constexpr std::uint32_t kMaterialLinksVersion = 0;

struct MaterialLinks {
  std::vector<MaterialLink> materials;  // in file order
  bool operator==(const MaterialLinks&) const = default;
};

// Reads a material links file. Throws FormatError if the version is not 0
// (the only one in the game's files; SporeModder FX describes a version 1
// that could not be checked), if the file is truncated, or if bytes follow
// the end of the list.
MaterialLinks read_material_links(std::span<const std::uint8_t> file);

// Writes a material links file. Throws std::invalid_argument if it cannot be
// represented: a material whose ID is 0xFFFFFFFF or that has over 255 textures.
std::vector<std::uint8_t> write_material_links(const MaterialLinks& links);

}  // namespace spode::formats
