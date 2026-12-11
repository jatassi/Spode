#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string_view>

#include "spode/assets/packages.hpp"
#include "spode/assets/part_mesh.hpp"
#include "spode/formats/dbpf.hpp"
#include "spode/formats/raster_pixels.hpp"

namespace spode::assets {

// A part of the game's creators (a mouth, a wheel, a roof), as its property
// file describes it.

// The properties read. Their IDs are from SporeModder FX's list of property
// names (GPL-3.0); they are not the hashes of the names.
inline constexpr std::uint32_t kPropModelMeshLod0 = 0x00F9EFBB;          // modelMeshLOD0
inline constexpr std::uint32_t kPropSkinpaintDiffuseTexture = 0x02424655;  // skinpaintDiffuseTexture

struct Part {
  // The part's property file, and the package it was read from.
  formats::ResourceKey properties;
  std::filesystem::path package;
  // The model the part names as its most detailed mesh.
  formats::ResourceKey model;
  // The texture the part names as the colors to paint on a creature's skin.
  // Creature parts have one; parts of buildings and vehicles do not.
  std::optional<formats::ResourceKey> diffuse_texture;
};

// Finds a part by name. A part's property file has the hash of the part's
// name as its instance ID, in a group for its kind of part, and names a model;
// `name` is that name (such as "ce_mouth_jaw_carnivore_01"), or the instance
// ID itself written as "0x" and hexadecimal digits. If property files in
// several groups fit, the name must say which: the group's ID in hexadecimal,
// an exclamation mark, then the name ("0x40626000!ce_mouth_jaw_carnivore_01").
//
// Throws std::runtime_error, with a message for the user, if no property file
// fits or several do, and FormatError if the one that fits cannot be read.
Part find_part(const Packages& packages, std::string_view name);

// What there is to draw of a part.
struct LoadedPart {
  PartMesh mesh;
  // The largest level of the part's diffuse texture, if the part names one.
  std::optional<formats::RgbaImage> texture;
};

// Reads a part's model with read_part_mesh() and, if the part names a diffuse
// texture, the first texture of that file with decode_raster().
//
// Throws std::runtime_error, with a message for the user, if the model or the
// texture is not an RW4 file or is not in the packages, and FormatError if
// one of them cannot be read or holds something those two readers refuse.
LoadedPart load_part(const Packages& packages, const Part& part);

}  // namespace spode::assets
