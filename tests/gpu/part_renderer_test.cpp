// Checks the part camera, then draws a made-up box off screen on a software
// adapter and compares the picture with a reference PNG.
//
// Usage: spode_part_renderer_test <reference.png> <actual.png>
// The picture drawn is always written to <actual.png>. To accept a deliberate
// change, copy that file over the reference.

#include <array>
#include <cmath>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

#include "../formats/check.hpp"
#include "spode/formats/png.hpp"
#include "spode/gpu/gpu.hpp"
#include "spode/gpu/part_renderer.hpp"

using spode::assets::PartMesh;
using spode::gpu::PartCamera;
using spode::gpu::PartView;
using spode::gpu::part_camera;

namespace {

constexpr std::uint32_t kWidth = 320;
constexpr std::uint32_t kHeight = 240;
// Software adapters of different versions may round colors differently and
// disagree about which pixels an edge covers, so a channel may be off by
// kChannelTolerance, and kPixelAllowance pixels of the 76,800 by more.
constexpr int kChannelTolerance = 3;
constexpr std::size_t kPixelAllowance = 150;
constexpr float kPi = 3.14159265f;

// A box from (-2, -1, -0.5) to (2, 1, 0.5): four vertices a face, with the
// face's normal, and the whole texture on every face.
PartMesh box() {
  PartMesh mesh;
  mesh.has_normals = mesh.has_uvs = true;
  const std::array<float, 3> half{2, 1, 0.5f};
  for (std::size_t axis = 0; axis < 3; ++axis) {
    for (const float side : {-1.0f, 1.0f}) {
      const std::size_t a = (axis + 1) % 3, b = (axis + 2) % 3;
      const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
      for (std::size_t corner = 0; corner < 4; ++corner) {
        const float u = corner % 2 == 0 ? 0.0f : 1.0f, v = corner < 2 ? 0.0f : 1.0f;
        spode::assets::PartVertex vertex;
        vertex.position[axis] = side * half[axis];
        vertex.position[a] = (u * 2 - 1) * half[a];
        vertex.position[b] = (v * 2 - 1) * half[b];
        vertex.normal[axis] = side;
        vertex.uv = {u, v};
        mesh.vertices.push_back(vertex);
      }
      for (const std::uint32_t corner : {0u, 1u, 2u, 2u, 1u, 3u}) mesh.indices.push_back(first + corner);
    }
  }
  return mesh;
}

// Eight by eight pixels in four squares: red and green above blue and yellow.
spode::formats::RgbaImage four_colors() {
  spode::formats::RgbaImage image;
  image.width = image.height = 8;
  for (std::uint32_t y = 0; y < 8; ++y) {
    for (std::uint32_t x = 0; x < 8; ++x) {
      const bool right = x >= 4, low = y >= 4;
      image.rgba.insert(image.rgba.end(), {std::uint8_t(right == low ? 255 : 0), std::uint8_t(right ? 255 : 0),
                                           std::uint8_t(low && !right ? 255 : 0), 255});
    }
  }
  return image;
}

// Where a point lands: clip-space x, y, z and w.
std::array<float, 4> project(const PartCamera& camera, const std::array<float, 3>& point) {
  std::array<float, 4> out{};
  for (std::size_t row = 0; row < 4; ++row) {
    out[row] = camera.model_to_clip[row * 4 + 3];
    for (std::size_t i = 0; i < 3; ++i) out[row] += camera.model_to_clip[row * 4 + i] * point[i];
  }
  return out;
}

bool near(float a, float b) { return std::fabs(a - b) < 1e-4f; }

void test_camera() {
  PartMesh mesh = box();
  // Off center, so that the camera has to find the middle.
  for (spode::assets::PartVertex& vertex : mesh.vertices) vertex.position[1] += 10;
  for (const float aspect : {4.0f / 3.0f, 0.5f}) {
    for (const PartView view : {PartView{0, 0}, PartView{1.0f, 0.5f}, PartView{4.0f, -1.2f}, PartView{0, 9.0f}}) {
      const PartCamera camera = part_camera(mesh, view, aspect);
      // The middle of the box is the middle of the picture, and every vertex
      // is inside the picture and between the near and far planes.
      const std::array<float, 4> middle = project(camera, {0, 10, 0});
      CHECK(near(middle[0], 0) && near(middle[1], 0) && middle[3] > 0);
      for (const spode::assets::PartVertex& vertex : mesh.vertices) {
        const std::array<float, 4> p = project(camera, vertex.position);
        CHECK(p[3] > 0 && std::fabs(p[0]) <= p[3] && std::fabs(p[1]) <= p[3] && p[2] >= 0 && p[2] <= p[3]);
      }
      const std::array<float, 3>& light = camera.to_light;
      CHECK(near(light[0] * light[0] + light[1] * light[1] + light[2] * light[2], 1));
    }
  }
  const PartCamera level = part_camera(mesh, {0, 0}, 1);
  // From the +X side with Z up, +Y is to the right and +Z is up, and what is
  // nearer the camera has the smaller depth.
  const std::array<float, 4> right = project(level, {0, 11, 0}), above = project(level, {0, 10, 0.5f});
  CHECK(right[0] > 0 && near(right[1], 0));
  // The box fills a good part of the picture: that point, 1 from the middle of
  // a box whose corners are 2.3 from it, is over a third of the way to the edge.
  CHECK(right[0] / right[3] > 0.33f);
  CHECK(above[1] > 0 && near(above[0], 0));
  CHECK(project(level, {2, 10, 0})[2] / project(level, {2, 10, 0})[3] < project(level, {-2, 10, 0})[2] / project(level, {-2, 10, 0})[3]);
  // A quarter turn puts the camera on the +Y side, where +X is to the left.
  CHECK(project(part_camera(mesh, {kPi / 2, 0}, 1), {1, 10, 0})[0] < 0);
  // Looking from above the horizontal, a higher point is still higher.
  CHECK(project(part_camera(mesh, {0, 0.5f}, 1), {0, 10, 0.5f})[1] > 0);

  // A pitch past straight up is held just short of it: the camera does not
  // go over the top, where the picture would turn upside down.
  const std::array<float, 4> held = project(part_camera(mesh, {0, 2.0f}, 1), {0, 10, 0.5f});
  const std::array<float, 4> steep = project(part_camera(mesh, {0, 1.5533f}, 1), {0, 10, 0.5f});
  for (std::size_t i = 0; i < 4; ++i) CHECK(near(held[i], steep[i]));

  // A mesh with nothing in it, and one that is a single point away from the
  // origin, still get a camera whose numbers are finite; the point is in the
  // middle of the picture.
  PartMesh point;
  point.vertices.resize(1);
  point.vertices[0].position = {3, -4, 5};
  for (const PartMesh& odd : {PartMesh{}, point}) {
    for (const float value : part_camera(odd, {0.3f, 0.3f}, 1).model_to_clip) CHECK(std::isfinite(value));
  }
  const std::array<float, 4> seen = project(part_camera(point, {0.3f, 0.3f}, 1), {3, -4, 5});
  CHECK(near(seen[0], 0) && near(seen[1], 0) && seen[3] > 0);
}

// The pixel at (x, y) as 0xRRGGBBAA.
std::uint32_t at(const std::vector<std::uint8_t>& rgba, std::uint32_t x, std::uint32_t y) {
  const std::uint8_t* p = &rgba[(std::size_t{y} * kWidth + x) * 4];
  return std::uint32_t{p[0]} << 24 | std::uint32_t{p[1]} << 16 | std::uint32_t{p[2]} << 8 | p[3];
}

int run(const std::string& reference_path, const std::string& actual_path) {
  test_camera();

  spode::gpu::GpuOptions options;
  options.software = true;
  const spode::gpu::Gpu gpu = spode::gpu::create_gpu(options);
  std::cout << "adapter: " << spode::gpu::describe_adapter(gpu.adapter) << '\n';

  // Without a texture or normals the box is one flat gray on the background.
  PartMesh plain = box();
  plain.has_normals = false;
  const std::vector<std::uint8_t> gray = spode::gpu::render_part(gpu, plain, nullptr, kWidth, kHeight, {0.5f, 0.4f});
  CHECK(at(gray, kWidth / 2, kHeight / 2) == 0xBEBEBEFF);
  CHECK(at(gray, 2, 2) == 0x292E38FF && at(gray, kWidth - 3, kHeight - 3) == 0x292E38FF);
  // A mesh with no triangles draws as the background alone.
  const std::vector<std::uint8_t> empty = spode::gpu::render_part(gpu, PartMesh{}, nullptr, kWidth, kHeight, {});
  CHECK(at(empty, kWidth / 2, kHeight / 2) == 0x292E38FF);

  const spode::formats::RgbaImage texture = four_colors();
  spode::formats::PngImage actual;
  actual.width = kWidth;
  actual.height = kHeight;
  actual.rgba = spode::gpu::render_part(gpu, box(), &texture, kWidth, kHeight, {5.3f, 0.45f});
  const std::vector<std::uint8_t> actual_file = spode::formats::write_png(actual);
  std::ofstream actual_stream(actual_path, std::ios::binary);
  actual_stream.write(reinterpret_cast<const char*>(actual_file.data()), static_cast<std::streamsize>(actual_file.size()));
  actual_stream.close();
  if (!actual_stream) {
    std::cerr << "cannot write the picture drawn to " << actual_path << '\n';
    return 1;
  }

  std::ifstream reference_stream(reference_path, std::ios::binary);
  if (!reference_stream) {
    std::cerr << "cannot open the reference image " << reference_path << '\n';
    return 1;
  }
  const std::vector<std::uint8_t> reference_file{std::istreambuf_iterator<char>(reference_stream), {}};
  const spode::formats::PngImage reference = spode::formats::read_png(reference_file);
  if (reference.width != kWidth || reference.height != kHeight) {
    std::cerr << "the reference image is not " << kWidth << " by " << kHeight << '\n';
    return 1;
  }
  std::size_t differing_pixels = 0;
  for (std::size_t pixel = 0; pixel < actual.rgba.size() / 4; ++pixel) {
    for (std::size_t channel = 0; channel < 4; ++channel) {
      if (std::abs(int{actual.rgba[pixel * 4 + channel]} - int{reference.rgba[pixel * 4 + channel]}) > kChannelTolerance) {
        ++differing_pixels;
        break;
      }
    }
  }
  std::cout << "pixels over the allowance of " << kChannelTolerance << " a channel: " << differing_pixels << " of "
            << kWidth * kHeight << " (allowed: " << kPixelAllowance << ")\n";
  if (differing_pixels > kPixelAllowance) {
    std::cerr << "the picture drawn does not match the reference; it is at " << actual_path << '\n';
    return 1;
  }
  return check_result();
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "usage: spode_part_renderer_test <reference.png> <actual.png>\n";
    return 2;
  }
  try {
    return run(argv[1], argv[2]);
  } catch (const std::exception& error) {
    std::cerr << "error: " << error.what() << '\n';
    return 1;
  }
}
