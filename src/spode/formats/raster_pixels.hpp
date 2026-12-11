#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "spode/formats/rw4_objects.hpp"

namespace spode::formats {

// Turns the pixels of an RW4 texture into plain RGBA, for the five formats the
// game's textures use: DXT1, DXT3 and DXT5 (the S3TC block formats, as
// Microsoft's Direct3D documentation describes them), A8R8G8B8 and L8.

// The Direct3D 9 format numbers of the textures that are not compressed.
inline constexpr std::uint32_t kRasterA8R8G8B8 = 21;
inline constexpr std::uint32_t kRasterL8 = 50;
// The compressed formats are named by four characters read as an integer.
inline constexpr std::uint32_t kRasterDxt1 = 0x31545844;
inline constexpr std::uint32_t kRasterDxt3 = 0x33545844;
inline constexpr std::uint32_t kRasterDxt5 = 0x35545844;

struct RgbaImage {
  std::uint32_t width = 0;
  std::uint32_t height = 0;
  // Four bytes a pixel (red, green, blue, alpha), rows from the top.
  std::vector<std::uint8_t> rgba;
  bool operator==(const RgbaImage&) const = default;
};

// Decodes a texture's largest mipmap level, which comes first in `pixels`
// (the buffer section that the raster's `data` refers to). The smaller levels
// that follow it are not read.
//
// A color between a DXT block's two end colors is worked out on 8-bit
// channels and rounded to nearest; graphics cards differ from that by a step
// or so. An L8 pixel becomes a gray with full alpha.
//
// Throws FormatError if the format is not one of the five, the raster is a
// cube map or has no pixels, or `pixels` is too short for the level.
RgbaImage decode_raster(const Rw4Raster& raster, std::span<const std::uint8_t> pixels);

}  // namespace spode::formats
