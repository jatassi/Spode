// Checks the picture that "spode view-part ... square --image" writes of the
// made-up square from the part test: seen from the default direction, the
// square's four texture colors are where they belong around the middle.
//
// Usage: spode_view_part_image_test <picture.png>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>

#include "../formats/check.hpp"
#include "spode/formats/png.hpp"

namespace {

// True if the pixel is near the color, in every channel.
bool is_color(const spode::formats::PngImage& image, std::uint32_t x, std::uint32_t y, int red, int green, int blue) {
  const std::uint8_t* p = &image.rgba[(std::size_t{y} * image.width + x) * 4];
  return std::abs(p[0] - red) <= 40 && std::abs(p[1] - green) <= 40 && std::abs(p[2] - blue) <= 40 && p[3] == 255;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  std::ifstream in(argv[1], std::ios::binary);
  if (!in) {
    std::cerr << "cannot open " << argv[1] << '\n';
    return 1;
  }
  const std::vector<std::uint8_t> file{std::istreambuf_iterator<char>(in), {}};
  const spode::formats::PngImage image = spode::formats::read_png(file);
  CHECK(image.width == 1024 && image.height == 768);
  if (image.width != 1024 || image.height != 768) return check_result();
  // The square has no normals, so its colors are the texture's own. It is seen
  // from the -Y side, a little to the right of it and above: -X is on the
  // left and +Z up, so the texture's top left (red) is the picture's. The
  // texture is two pixels a side and blends between them, so each color is
  // looked for near the middle of its quarter of the square.
  CHECK(is_color(image, 410, 255, 255, 0, 0));
  CHECK(is_color(image, 620, 270, 0, 255, 0));
  CHECK(is_color(image, 410, 480, 0, 0, 255));
  CHECK(is_color(image, 620, 520, 255, 255, 255));
  // The background, in the corners.
  CHECK(is_color(image, 5, 5, 41, 46, 56) && is_color(image, 1018, 762, 41, 46, 56));
  return check_result();
}
