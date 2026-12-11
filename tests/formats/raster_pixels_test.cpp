#include "spode/formats/raster_pixels.hpp"

#include <cstdint>
#include <vector>

#include "check.hpp"
#include "spode/formats/format_error.hpp"

using namespace spode::formats;
using Bytes = std::vector<std::uint8_t>;

namespace {

Rw4Raster raster(std::uint32_t format, std::uint16_t width, std::uint16_t height) {
  Rw4Raster out;
  out.format = format;
  out.width = width;
  out.height = height;
  return out;
}

// The pixel at (x, y) as 0xRRGGBBAA.
std::uint32_t at(const RgbaImage& image, std::uint32_t x, std::uint32_t y) {
  const std::uint8_t* p = &image.rgba[(std::size_t{y} * image.width + x) * 4];
  return std::uint32_t{p[0]} << 24 | std::uint32_t{p[1]} << 16 | std::uint32_t{p[2]} << 8 | p[3];
}

// Color bytes for a block: end colors red (0xF800) and blue (0x001F) in the
// order given, then a first row that uses palette entries 0, 1, 2, 3 from the
// left, and three rows of entry 0, 1 and 3.
Bytes colors(bool red_first) {
  const Bytes red{0x00, 0xF8}, blue{0x1F, 0x00};
  Bytes out = red_first ? red : blue;
  out.insert(out.end(), red_first ? blue.begin() : red.begin(), red_first ? blue.end() : red.end());
  out.insert(out.end(), {0xE4, 0x00, 0x55, 0xFF});
  return out;
}

void test_dxt1() {
  // The first end color is the larger number: four colors, the middle two a
  // third and two thirds of the way.
  const RgbaImage four = decode_raster(raster(kRasterDxt1, 4, 4), colors(true));
  CHECK(four.width == 4 && four.height == 4 && four.rgba.size() == 64);
  CHECK(at(four, 0, 0) == 0xFF0000FF);
  CHECK(at(four, 1, 0) == 0x0000FFFF);
  CHECK(at(four, 2, 0) == 0xAA0055FF);
  CHECK(at(four, 3, 0) == 0x5500AAFF);
  CHECK(at(four, 0, 1) == 0xFF0000FF && at(four, 3, 1) == 0xFF0000FF);
  CHECK(at(four, 0, 2) == 0x0000FFFF && at(four, 3, 2) == 0x0000FFFF);
  CHECK(at(four, 0, 3) == 0x5500AAFF && at(four, 3, 3) == 0x5500AAFF);

  // Otherwise three colors, the third halfway, and a transparent black.
  const RgbaImage three = decode_raster(raster(kRasterDxt1, 4, 4), colors(false));
  CHECK(at(three, 0, 0) == 0x0000FFFF);
  CHECK(at(three, 1, 0) == 0xFF0000FF);
  CHECK(at(three, 2, 0) == 0x800080FF);
  CHECK(at(three, 3, 0) == 0x00000000);

  // A 16-bit color's channels are widened by repeating their top bits:
  // 0x8410 is red 16 of 31, green 32 of 63, blue 16 of 31.
  const RgbaImage gray = decode_raster(raster(kRasterDxt1, 4, 4), Bytes{0x10, 0x84, 0x00, 0x00, 0, 0, 0, 0});
  CHECK(at(gray, 2, 2) == 0x848284FF);

  // Equal end colors are the three-color mode: entry 3 is transparent.
  const RgbaImage equal = decode_raster(raster(kRasterDxt1, 4, 4), Bytes{0x00, 0xF8, 0x00, 0xF8, 0xE4, 0, 0, 0});
  CHECK(at(equal, 2, 0) == 0xFF0000FF && at(equal, 3, 0) == 0x00000000);
}

void test_blocks_and_sides() {
  // 6 by 5 pixels are four blocks, two to a row; the pixels past the sides
  // are dropped. The blocks are all red, all blue, all blue, all red.
  Bytes pixels;
  for (const bool red : {true, false, false, true}) {
    const Bytes block{0x00, 0xF8, 0x1F, 0x00, 0, 0, 0, 0};
    const Bytes other{0x1F, 0x00, 0x00, 0xF8, 0, 0, 0, 0};
    pixels.insert(pixels.end(), red ? block.begin() : other.begin(), red ? block.end() : other.end());
  }
  const RgbaImage image = decode_raster(raster(kRasterDxt1, 6, 5), pixels);
  CHECK(image.width == 6 && image.height == 5 && image.rgba.size() == 120);
  CHECK(at(image, 3, 3) == 0xFF0000FF);
  CHECK(at(image, 4, 3) == 0x0000FFFF && at(image, 5, 0) == 0x0000FFFF);
  CHECK(at(image, 3, 4) == 0x0000FFFF);
  CHECK(at(image, 4, 4) == 0xFF0000FF && at(image, 5, 4) == 0xFF0000FF);
  // The smaller mipmap levels follow the largest and are left alone.
  Bytes with_levels = pixels;
  with_levels.resize(pixels.size() + 40, 0xEE);
  CHECK(decode_raster(raster(kRasterDxt1, 6, 5), with_levels) == image);
  pixels.pop_back();
  CHECK_THROWS(decode_raster(raster(kRasterDxt1, 6, 5), pixels), FormatError);
}

void test_dxt3() {
  // Alpha is four bits a pixel, low half of each byte first. The colors are
  // always four, even with the smaller end color first.
  Bytes pixels{0x10, 0xF8, 0, 0, 0, 0, 0, 0x7F};
  const Bytes color = colors(false);
  pixels.insert(pixels.end(), color.begin(), color.end());
  const RgbaImage image = decode_raster(raster(kRasterDxt3, 4, 4), pixels);
  CHECK(at(image, 0, 0) == 0x0000FF00);
  CHECK(at(image, 1, 0) == 0xFF000011);
  CHECK(at(image, 2, 0) == 0x5500AA88);
  CHECK(at(image, 3, 0) == 0xAA0055FF);
  CHECK(at(image, 2, 3) == 0xAA0055FF && at(image, 3, 3) == 0xAA005577);
  pixels.pop_back();
  CHECK_THROWS(decode_raster(raster(kRasterDxt3, 4, 4), pixels), FormatError);
}

void test_dxt5() {
  // Three bits a pixel, lowest first. The 16 pixels use entries 0 to 7 twice:
  // the 24 bits 0xFAC688 hold 0, 1, 2 ... 7.
  const Bytes entries{0x88, 0xC6, 0xFA, 0x88, 0xC6, 0xFA};
  const Bytes color = colors(true);

  // The first end alpha is the larger: six values between the two.
  Bytes eight{255, 0};
  eight.insert(eight.end(), entries.begin(), entries.end());
  eight.insert(eight.end(), color.begin(), color.end());
  const RgbaImage a = decode_raster(raster(kRasterDxt5, 4, 4), eight);
  const std::uint8_t expected_eight[] = {255, 0, 219, 182, 146, 109, 73, 36};
  for (std::uint32_t i = 0; i < 16; ++i) CHECK((at(a, i % 4, i / 4) & 0xFF) == expected_eight[i % 8]);
  CHECK(at(a, 2, 0) == 0xAA0055DB);

  // Otherwise four values between the two, then 0 and 255.
  Bytes six{0, 255};
  six.insert(six.end(), entries.begin(), entries.end());
  six.insert(six.end(), color.begin(), color.end());
  const RgbaImage b = decode_raster(raster(kRasterDxt5, 4, 4), six);
  const std::uint8_t expected_six[] = {0, 255, 51, 102, 153, 204, 0, 255};
  for (std::uint32_t i = 0; i < 16; ++i) CHECK((at(b, i % 4, i / 4) & 0xFF) == expected_six[i % 8]);

  // Equal end alphas are that second mode too: entries 6 and 7 are 0 and 255.
  six[0] = six[1] = 100;
  const RgbaImage c = decode_raster(raster(kRasterDxt5, 4, 4), six);
  const std::uint8_t expected_equal[] = {100, 100, 100, 100, 100, 100, 0, 255};
  for (std::uint32_t i = 0; i < 16; ++i) CHECK((at(c, i % 4, i / 4) & 0xFF) == expected_equal[i % 8]);
}

void test_plain_formats() {
  const RgbaImage color = decode_raster(raster(kRasterA8R8G8B8, 2, 1), Bytes{0x33, 0x22, 0x11, 0x44, 0x77, 0x66, 0x55, 0x88});
  CHECK(color.width == 2 && color.height == 1);
  CHECK(at(color, 0, 0) == 0x11223344 && at(color, 1, 0) == 0x55667788);
  CHECK_THROWS(decode_raster(raster(kRasterA8R8G8B8, 2, 1), Bytes(7)), FormatError);

  const RgbaImage gray = decode_raster(raster(kRasterL8, 1, 2), Bytes{0x12, 0xFE});
  CHECK(at(gray, 0, 0) == 0x121212FF && at(gray, 0, 1) == 0xFEFEFEFF);
  CHECK_THROWS(decode_raster(raster(kRasterL8, 1, 2), Bytes(1)), FormatError);
}

void test_refusals() {
  const Bytes pixels(64);
  CHECK_THROWS(decode_raster(raster(22, 4, 4), pixels), FormatError);  // X8R8G8B8
  CHECK_THROWS(decode_raster(raster(kRasterDxt1, 0, 4), pixels), FormatError);
  CHECK_THROWS(decode_raster(raster(kRasterDxt1, 4, 0), pixels), FormatError);
  Rw4Raster cube = raster(kRasterDxt1, 4, 4);
  cube.flags |= kRw4RasterCube;
  CHECK_THROWS(decode_raster(cube, pixels), FormatError);
}

}  // namespace

int main() {
  test_dxt1();
  test_blocks_and_sides();
  test_dxt3();
  test_dxt5();
  test_plain_formats();
  test_refusals();
  return check_result();
}
