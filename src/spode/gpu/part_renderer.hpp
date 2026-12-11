#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include <webgpu/webgpu_cpp.h>

#include "spode/assets/part_mesh.hpp"
#include "spode/formats/raster_pixels.hpp"
#include "spode/gpu/gpu.hpp"

namespace spode::gpu {

// Draws one part on its own: a first, plain way to look at the game's models.
// The shader is Spode's own stand-in (the texture's color under one light),
// not the game's materials, so the picture is not meant to match the game's.

// Where the part is looked at from. The camera circles the middle of the
// part's bounding box, far enough to see all of it, with the Z axis up.
struct PartView {
  // Radians around the Z axis; at 0 the camera is on the +X side.
  float yaw = 0;
  // Radians above the horizontal, kept within 89 degrees either way.
  float pitch = 0;
};

// What turns a point of the model into a point on the screen, and where the
// light is for that view.
struct PartCamera {
  // Row-major: a clip-space position is this matrix times (x, y, z, 1).
  // Depth runs from 0 at the near plane to 1 at the far plane.
  std::array<float, 16> model_to_clip{};
  // A unit vector from the part toward the light, which sits up and to the
  // left of the camera.
  std::array<float, 3> to_light{};
};

// Positions are taken to be right-handed, as the game's modding tools treat
// them; that has not been checked against the game's own picture. `aspect` is
// the picture's width over its height. A mesh with no vertices gets a camera
// around the origin.
PartCamera part_camera(const assets::PartMesh& mesh, const PartView& view, float aspect);

class PartRenderer {
 public:
  // `texture` may be null: the part is then drawn in plain gray. Only the
  // texture's colors are used, not its alpha, and it repeats outside 0 to 1.
  // `target_format` is the format of the textures draw() is given.
  PartRenderer(const Gpu& gpu, const assets::PartMesh& mesh, const formats::RgbaImage* texture,
               wgpu::TextureFormat target_format);

  // Clears `target`, which is `width` by `height` pixels, and draws the part.
  // Both sides of every triangle are drawn.
  void draw(const wgpu::TextureView& target, std::uint32_t width, std::uint32_t height, const PartView& view);

 private:
  wgpu::Device device_;
  assets::PartMesh mesh_;  // only its vertices' positions are needed after construction
  wgpu::RenderPipeline pipeline_;
  wgpu::Buffer vertices_;
  wgpu::Buffer indices_;
  wgpu::Buffer uniforms_;
  wgpu::BindGroup bind_group_;
  wgpu::Texture depth_;
  std::uint32_t index_count_ = 0;
};

// Draws the part off screen and returns the picture as read_rgba() does.
std::vector<std::uint8_t> render_part(const Gpu& gpu, const assets::PartMesh& mesh, const formats::RgbaImage* texture,
                                      std::uint32_t width, std::uint32_t height, const PartView& view);

}  // namespace spode::gpu
