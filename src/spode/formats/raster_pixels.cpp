#include "spode/formats/raster_pixels.hpp"

#include <array>
#include <cstddef>

#include "spode/formats/format_error.hpp"

namespace spode::formats {
namespace {

using Color = std::array<std::uint8_t, 4>;

// A 16-bit color (5 bits red, 6 green, 5 blue) widened to 8 bits a channel by
// repeating its top bits, so that the largest value becomes 255.
Color from_565(std::uint32_t color) {
  const std::uint32_t r = color >> 11, g = (color >> 5) & 0x3F, b = color & 0x1F;
  return {static_cast<std::uint8_t>(r << 3 | r >> 2), static_cast<std::uint8_t>(g << 2 | g >> 4),
          static_cast<std::uint8_t>(b << 3 | b >> 2), 255};
}

// The color `numerator`/`denominator` of the way from a to b, rounded to nearest.
Color between(const Color& a, const Color& b, int numerator, int denominator) {
  Color out{0, 0, 0, 255};
  for (std::size_t i = 0; i < 3; ++i) {
    out[i] = static_cast<std::uint8_t>((a[i] * (denominator - numerator) + b[i] * numerator + denominator / 2) / denominator);
  }
  return out;
}

// Decodes the 8-byte color part of a block into 16 pixels, rows from the top.
// DXT1 alone has the mode with three colors and a transparent black.
void decode_colors(const std::uint8_t* block, bool dxt1, std::array<Color, 16>& out) {
  const std::uint32_t c0 = block[0] | block[1] << 8, c1 = block[2] | block[3] << 8;
  std::array<Color, 4> palette{from_565(c0), from_565(c1)};
  if (!dxt1 || c0 > c1) {
    palette[2] = between(palette[0], palette[1], 1, 3);
    palette[3] = between(palette[0], palette[1], 2, 3);
  } else {
    palette[2] = between(palette[0], palette[1], 1, 2);
    palette[3] = {0, 0, 0, 0};
  }
  for (std::size_t i = 0; i < 16; ++i) out[i] = palette[(block[4 + i / 4] >> (2 * (i % 4))) & 3];
}

// DXT3: four bits of alpha a pixel, widened to eight by repeating them.
void decode_alpha_dxt3(const std::uint8_t* block, std::array<Color, 16>& out) {
  for (std::size_t i = 0; i < 16; ++i) {
    out[i][3] = static_cast<std::uint8_t>(((block[i / 2] >> (4 * (i % 2))) & 0xF) * 17);
  }
}

// DXT5: two end alphas, and three bits a pixel that pick one of them, a value
// between them, or (when the first end is not the larger) 0 or 255.
void decode_alpha_dxt5(const std::uint8_t* block, std::array<Color, 16>& out) {
  const int a0 = block[0], a1 = block[1];
  std::array<std::uint8_t, 8> palette{block[0], block[1]};
  const int steps = a0 > a1 ? 7 : 5;
  for (int i = 1; i < steps; ++i) {
    palette[static_cast<std::size_t>(i) + 1] = static_cast<std::uint8_t>((a0 * (steps - i) + a1 * i + steps / 2) / steps);
  }
  if (steps == 5) {
    palette[6] = 0;
    palette[7] = 255;
  }
  std::uint64_t bits = 0;
  for (std::size_t i = 0; i < 6; ++i) bits |= std::uint64_t{block[2 + i]} << (8 * i);
  for (std::size_t i = 0; i < 16; ++i) out[i][3] = palette[(bits >> (3 * i)) & 7];
}

}  // namespace

RgbaImage decode_raster(const Rw4Raster& raster, std::span<const std::uint8_t> pixels) {
  if (raster.flags & kRw4RasterCube) throw FormatError("raster: cube maps are not decoded");
  if (raster.width == 0 || raster.height == 0) throw FormatError("raster: the texture has no pixels");
  RgbaImage image;
  image.width = raster.width;
  image.height = raster.height;
  const std::size_t width = raster.width, height = raster.height;
  image.rgba.resize(width * height * 4);

  if (raster.format == kRasterA8R8G8B8 || raster.format == kRasterL8) {
    const std::size_t pixel_size = raster.format == kRasterL8 ? 1 : 4;
    if (pixels.size() < width * height * pixel_size) throw FormatError("raster: the pixel data is too short");
    for (std::size_t i = 0; i < width * height; ++i) {
      std::uint8_t* out = &image.rgba[i * 4];
      if (raster.format == kRasterL8) {
        out[0] = out[1] = out[2] = pixels[i];
        out[3] = 255;
      } else {
        // The bytes of a little-endian A8R8G8B8 pixel are blue, green, red, alpha.
        out[0] = pixels[i * 4 + 2];
        out[1] = pixels[i * 4 + 1];
        out[2] = pixels[i * 4];
        out[3] = pixels[i * 4 + 3];
      }
    }
    return image;
  }

  if (raster.format != kRasterDxt1 && raster.format != kRasterDxt3 && raster.format != kRasterDxt5) {
    throw FormatError("raster: the format is not DXT1, DXT3, DXT5, A8R8G8B8 or L8");
  }
  // The image is cut into blocks of 4 by 4 pixels; a side that is not a
  // multiple of 4 still gets a whole block, whose extra pixels are dropped.
  const bool dxt1 = raster.format == kRasterDxt1;
  const std::size_t block_size = dxt1 ? 8 : 16;
  const std::size_t blocks_wide = (width + 3) / 4, blocks_high = (height + 3) / 4;
  if (pixels.size() < blocks_wide * blocks_high * block_size) throw FormatError("raster: the pixel data is too short");
  std::array<Color, 16> block{};
  for (std::size_t by = 0; by < blocks_high; ++by) {
    for (std::size_t bx = 0; bx < blocks_wide; ++bx) {
      const std::uint8_t* data = &pixels[(by * blocks_wide + bx) * block_size];
      decode_colors(dxt1 ? data : data + 8, dxt1, block);
      if (raster.format == kRasterDxt3) decode_alpha_dxt3(data, block);
      if (raster.format == kRasterDxt5) decode_alpha_dxt5(data, block);
      for (std::size_t y = 0; y < 4 && by * 4 + y < height; ++y) {
        for (std::size_t x = 0; x < 4 && bx * 4 + x < width; ++x) {
          const Color& color = block[y * 4 + x];
          std::uint8_t* out = &image.rgba[((by * 4 + y) * width + bx * 4 + x) * 4];
          for (std::size_t i = 0; i < 4; ++i) out[i] = color[i];
        }
      }
    }
  }
  return image;
}

}  // namespace spode::formats
