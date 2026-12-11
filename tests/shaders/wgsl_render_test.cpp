// Runs translated shaders in Dawn, on a software adapter, and compares what
// they draw with values worked out by hand from Direct3D 9's description of
// each instruction. Every shader here is assembled for this test.
//
// Each case draws one triangle that covers a 4 by 4 target, so every pixel
// must have the one expected color.

#include <array>
#include <cmath>
#include <cstdint>
#include <exception>
#include <iostream>
#include <string>
#include <vector>

#include "assemble.hpp"
#include "spode/gpu/gpu.hpp"
#include "spode/shaders/d3d9_to_wgsl.hpp"

using namespace spode::shaders;
using namespace assemble;
using Bytes = std::vector<std::uint8_t>;
using R = RegisterType;

namespace {

constexpr std::uint32_t kSize = 4;
constexpr std::array<float, 4> kClearColor{0.2f, 0.4f, 0.6f, 0.8f};

// The constants both stages get. Those not listed are zero.
struct Constant {
  unsigned number;
  std::array<float, 4> value;
};
constexpr Constant kConstants[] = {
    {0, {0.5f, 0.25f, 0.75f, 1.0f}},  {1, {2.0f, 4.0f, 0.125f, -1.0f}}, {2, {0.1f, 0.2f, 0.3f, 0.4f}},
    {3, {3.0f, 0.0f, -0.5f, 0.6f}},   {4, {1.0f, 2.0f, 3.0f, 4.0f}},    {5, {2.6f, 0.0f, 0.0f, 0.0f}},
    {10, {0.1f, 0.0f, 0.0f, 0.5f}},   {11, {0.2f, 0.25f, 0.0f, 0.5f}},  {12, {0.3f, 0.5f, 0.0f, 0.5f}},
    {13, {0.05f, 0.125f, 0.0f, 0.5f}},
};
// The 2D texture at s0, 2 by 2, rows from the top: red, green; blue, white.
constexpr std::uint8_t kTexture[] = {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255};
// The cube texture at s1, 1 by 1: this color on the +x face and opaque black on the others.
constexpr std::uint8_t kCubeFace[] = {51, 102, 153, 204};

// Swizzles that repeat one component, as scalar operands are written.
constexpr std::uint32_t kX = swizzle(0, 0, 0, 0), kY = swizzle(1, 1, 1, 1), kZ = swizzle(2, 2, 2, 2), kW = swizzle(3, 3, 3, 3);
constexpr unsigned kNegate = 1, kAbs = 11;
constexpr unsigned kMaskX = 1, kMaskY = 2, kMaskZ = 4, kMaskW = 8;

std::uint32_t r(unsigned n, std::uint32_t swz = kXyzw, unsigned modifier = 0) { return src(R::kTemp, n, swz, modifier); }
std::uint32_t c(unsigned n, std::uint32_t swz = kXyzw, unsigned modifier = 0) { return src(R::kConst, n, swz, modifier); }
std::uint32_t rd(unsigned n, unsigned mask = 0xF, unsigned modifiers = 0) { return dst(R::kTemp, n, mask, modifiers); }

// A model 3 vertex shader: the position from v0, then `body`, which leaves texture coordinate 0 in o1.
Bytes vertex_shader(std::initializer_list<Tokens> body) {
  Tokens all{vs(3, 0)};
  for (const Tokens& tokens : {dcl(dst(R::kInput, 0), 0), dcl(dst(R::kOutput, 0), 0), dcl(dst(R::kOutput, 1), 5, 0),
                               op(Opcode::kMov, {dst(R::kOutput, 0), src(R::kInput, 0)})}) {
    all.insert(all.end(), tokens.begin(), tokens.end());
  }
  for (const Tokens& tokens : body) all.insert(all.end(), tokens.begin(), tokens.end());
  return shader(all[0], {Tokens(all.begin() + 1, all.end())});
}
// A model 3 pixel shader: texture coordinate 0 in v0, the two samplers, then `body`, which writes oC0.
Bytes pixel_shader(std::initializer_list<Tokens> body) {
  Tokens all;
  for (const Tokens& tokens : {dcl(dst(R::kInput, 0), 5, 0), dcl(dst(R::kSampler, 0), 0, 0, 2), dcl(dst(R::kSampler, 1), 0, 0, 3)}) {
    all.insert(all.end(), tokens.begin(), tokens.end());
  }
  for (const Tokens& tokens : body) all.insert(all.end(), tokens.begin(), tokens.end());
  return shader(ps(3, 0), {all});
}
// Hands constant c0 to the pixel shader as texture coordinate 0.
Bytes plain_vertex_shader() { return vertex_shader({op(Opcode::kMov, {dst(R::kOutput, 1), c(0)})}); }
// Draws texture coordinate 0 as the color.
Bytes plain_pixel_shader() { return pixel_shader({op(Opcode::kMov, {dst(R::kColorOut, 0), src(R::kInput, 0)})}); }

struct Case {
  const char* name;
  Bytes vertex;
  Bytes pixel;
  std::array<float, 4> expected;  // red, green, blue, alpha, each 0 to 1
};

std::vector<Case> cases() {
  std::vector<Case> all;
  const std::uint32_t v0 = src(R::kInput, 0);   // in the pixel shaders below: c0 = (0.5, 0.25, 0.75, 1)
  const std::uint32_t color = dst(R::kColorOut, 0);

  all.push_back({"pixel arithmetic", plain_vertex_shader(), pixel_shader({
      def(20, 0.25f, 0.5f, 2.0f, -0.75f),
      op(Opcode::kMul, {rd(0), v0, c(1)}),                                   // r0 = (1, 1, 0.09375, -1)
      op(Opcode::kAdd, {rd(1), r(0), c(20)}),                                // r1 = (1.25, 1.5, 2.09375, -1.75)
      op(Opcode::kSub, {rd(2), r(1), c(0)}),                                 // r2 = (0.75, 1.25, 1.34375, -2.75)
      // r2 * c2 = (0.075, 0.25, 0.403125, -1.1), plus c2.wzyx = (0.4, 0.3, 0.2, 0.1), clamped
      op(Opcode::kMad, {rd(3, 0xF, 1), r(2), c(2), c(2, swizzle(3, 2, 1, 0))}),   // r3 = (0.475, 0.55, 0.603125, 0)
      op(Opcode::kAdd, {rd(3, kMaskW), r(3, kW), c(3, kZ, kAbs)}),           // r3.w = 0 + |-0.5| = 0.5
      op(Opcode::kMov, {color, r(3)}),
  }), {0.475f, 0.55f, 0.603125f, 0.5f}});

  all.push_back({"pixel products and choices", plain_vertex_shader(), pixel_shader({
      op(Opcode::kDp3, {rd(0, kMaskX), v0, c(2)}),                           // 0.05 + 0.05 + 0.225 = 0.325
      op(Opcode::kDp4, {rd(0, kMaskY), v0, c(2)}),                           // 0.325 + 0.4 = 0.725
      op(Opcode::kDp2Add, {rd(0, kMaskZ), v0, c(2), c(2, kW)}),              // 0.05 + 0.05 + 0.4 = 0.5
      op(Opcode::kMov, {rd(0, kMaskW), c(0, kY)}),                           // r0 = (0.325, 0.725, 0.5, 0.25)
      op(Opcode::kCmp, {rd(1), c(3), c(0), c(2)}),                           // c3 = (3, 0, -0.5, 0.6): r1 = (0.5, 0.25, 0.3, 1)
      // c0 * (r1 - r0) + r0 = (0.5 * 0.175 + 0.325, 0.25 * -0.475 + 0.725, 0.75 * -0.2 + 0.5, 1 * 0.75 + 0.25)
      op(Opcode::kLrp, {rd(2), c(0), r(1), r(0)}),                           // r2 = (0.4125, 0.60625, 0.35, 1)
      op(Opcode::kMin, {rd(2, kMaskW), r(2), c(2, kW)}),                     // min(1, 0.4) = 0.4
      op(Opcode::kMax, {rd(2, kMaskW), r(2), c(3, kW)}),                     // max(0.4, 0.6) = 0.6
      op(Opcode::kMov, {color, r(2)}),
  }), {0.4125f, 0.60625f, 0.35f, 0.6f}});

  all.push_back({"pixel functions", plain_vertex_shader(), pixel_shader({
      def(20, 3.0f, 0.0f, 4.0f, 2.5f),
      op(Opcode::kRcp, {rd(0, kMaskX), c(1, kY)}),                           // 1 / 4 = 0.25
      op(Opcode::kRsq, {rd(0, kMaskY), c(1, kY, kNegate)}),                  // 1 / sqrt(|-4|) = 0.5
      op(Opcode::kPow, {rd(0, kMaskZ), c(0, kZ, kNegate), c(1, kX)}),        // |-0.75| ^ 2 = 0.5625
      op(Opcode::kExp, {rd(0, kMaskW), c(1, kW)}),                           // 2 ^ -1 = 0.5
      op(Opcode::kLog, {rd(1, kMaskX), c(1, kZ)}),                           // log2(0.125) = -3
      op(Opcode::kMul, {rd(1, kMaskX), r(1, kX), c(0, kY, kNegate)}),        // -3 * -0.25 = 0.75
      op(Opcode::kFrc, {rd(1, kMaskY), c(2, kZ, kNegate)}),                  // -0.3 - floor(-0.3) = 0.7
      op(Opcode::kAbs, {rd(1, kMaskZ), c(3, kZ)}),                           // |-0.5| = 0.5
      op(Opcode::kNrm, {rd(2), c(20)}),                                      // (3, 0, 4, 2.5) / 5 = (0.6, 0, 0.8, 0.5)
      op(Opcode::kMul, {rd(1, kMaskW), r(2, kX), r(2, kW)}),                 // 0.6 * 0.5 = 0.3
      op(Opcode::kMul, {rd(0), r(0), r(1)}),                                 // (0.25, 0.5, 0.5625, 0.5) * (0.75, 0.7, 0.5, 0.3)
      op(Opcode::kMov, {color, r(0)}),
  }), {0.1875f, 0.35f, 0.28125f, 0.15f}});

  all.push_back({"vertex comparisons, lit and sincos", vertex_shader({
      def(20, 0.5f, 0.25f, 0.0f, 2.0f),
      def(21, 0.5235988f, 0.0f, 0.0f, 0.0f),   // 30 degrees
      def(22, -1.0f, 0.5f, 0.0f, 2.0f),
      op(Opcode::kSlt, {rd(0), c(2), c(0, kY)}),                             // (0.1, 0.2, 0.3, 0.4) < 0.25: (1, 1, 0, 0)
      op(Opcode::kSge, {rd(1), c(2), c(0, kY)}),                             // (0, 0, 1, 1)
      op(Opcode::kMul, {rd(0), r(0), c(0, kX)}),                             // (0.5, 0.5, 0, 0)
      op(Opcode::kMad, {rd(0), r(1), c(0, kZ), r(0)}),                       // r0 = (0.5, 0.5, 0.75, 0.75)
      op(Opcode::kLit, {rd(2), c(20)}),                                      // (1, 0.5, 0.25 ^ 2, 1) = (1, 0.5, 0.0625, 1)
      op(Opcode::kSinCos, {rd(3, kMaskX | kMaskY), c(21, kX)}),              // (cos 30, sin 30) = (0.8660254, 0.5)
      op(Opcode::kMul, {rd(4, kMaskX), r(0, kX), r(2, kY)}),                 // 0.5 * 0.5 = 0.25
      op(Opcode::kMul, {rd(4, kMaskY), r(0, kZ), r(2, kZ)}),                 // 0.75 * 0.0625 = 0.046875
      op(Opcode::kMov, {rd(4, kMaskZ | kMaskW), r(3, swizzle(0, 0, 0, 1))}), // z = cos, w = sin
      op(Opcode::kLit, {rd(5), c(22)}),                                      // x is negative: (1, 0, 0, 1)
      op(Opcode::kAdd, {rd(4, kMaskX | kMaskY), r(4), r(5, swizzle(1, 2, 2, 2))}),   // adds (0, 0)
      op(Opcode::kMov, {dst(R::kOutput, 1), r(4)}),
  }), plain_pixel_shader(), {0.25f, 0.046875f, 0.8660254f, 0.5f}});

  const std::uint32_t a0x = src(R::kAddressOrTexture, 0, kX), a0y = src(R::kAddressOrTexture, 0, kY), aL = src(R::kLoop, 0);
  all.push_back({"vertex loops, branches and relative addressing", vertex_shader({
      op(Opcode::kDefI, {dst(R::kConstInt, 0), 2, 1, 2, 0}),                 // twice, aL from 1 in steps of 2
      op(Opcode::kDefI, {dst(R::kConstInt, 1), 2, 0, 0, 0}),                 // twice
      op(Opcode::kMov, {rd(0), c(3, kY)}),                                   // r0 = 0
      op(Opcode::kLoop, {aL, src(R::kConstInt, 0)}),
      op(Opcode::kAdd, {rd(0), r(0), c(9) | kRelative, aL}),                 // c[1 + 9] + c[3 + 9] = (0.4, 0.5, 0, 1)
      op(Opcode::kEndLoop),
      op(Opcode::kRep, {src(R::kConstInt, 1)}),
      op(Opcode::kMul, {rd(0, kMaskW), r(0, kW), c(0, kX)}),                 // 1 * 0.5 * 0.5 = 0.25
      op(Opcode::kEndRep),
      op(Opcode::kMovA, {dst(R::kAddressOrTexture, 0), c(4)}),               // a0 = (1, 2, 3, 4)
      op(Opcode::kMovA, {dst(R::kAddressOrTexture, 0, kMaskX), c(5)}),       // a0.x = round(2.6) = 3
      op(Opcode::kIfC, {r(0, kX), c(0, kX)}, 4),                             // 0.4 < 0.5: yes
      op(Opcode::kMov, {rd(0, kMaskZ), c(10, kY) | kRelative, a0x}),         // c[3 + 10].y = 0.125
      op(Opcode::kElse),
      op(Opcode::kMov, {rd(0, kMaskZ), c(0, kW)}),
      op(Opcode::kEndIf),
      op(Opcode::kIfC, {r(0, kX), c(0, kX)}, 3),                             // 0.4 >= 0.5: no
      op(Opcode::kMov, {rd(0, kMaskY), c(0, kW)}),
      op(Opcode::kElse),
      // 0.5 - c[a0.y + 0].y = 0.5 - c2.y = 0.3
      op(Opcode::kAdd, {rd(0, kMaskY), r(0, kY), c(0, kY, kNegate) | kRelative, a0y}),
      op(Opcode::kEndIf),
      op(Opcode::kMov, {dst(R::kOutput, 1), r(0)}),
  }), plain_pixel_shader(), {0.4f, 0.3f, 0.125f, 0.25f}});

  all.push_back({"2D texture, plain and projected", plain_vertex_shader(), pixel_shader({
      def(20, 0.75f, 0.25f, 0.0f, 2.0f),   // the top right texel: green
      def(21, 0.5f, 1.5f, 0.0f, 2.0f),     // divided by w, (0.25, 0.75): the bottom left texel, blue
      op(Opcode::kMov, {rd(2), c(20)}),
      op(Opcode::kMov, {rd(3), c(21)}),
      op(Opcode::kTexLd, {rd(0), r(2), src(R::kSampler, 0)}),                // (0, 1, 0, 1)
      op(Opcode::kTexLd, {rd(1), r(3), src(R::kSampler, 0)}, 1),             // (0, 0, 1, 1)
      op(Opcode::kMul, {rd(0), r(0), c(0, kZ)}),                             // (0, 0.75, 0, 0.75)
      op(Opcode::kMad, {rd(0), r(1), c(0, kY), r(0)}),                       // plus (0, 0, 0.25, 0.25)
      op(Opcode::kTexKill, {rd(2)}),                                         // nothing in r2 is negative
      op(Opcode::kMov, {color, r(0)}),
  }), {0.0f, 0.75f, 0.25f, 1.0f}});

  all.push_back({"cube texture with a swizzle", plain_vertex_shader(), pixel_shader({
      def(20, 1.0f, 0.25f, -0.25f, 0.0f),  // points at the +x face: (0.2, 0.4, 0.6, 0.8)
      op(Opcode::kMov, {rd(0), c(20)}),
      op(Opcode::kTexLd, {rd(1), r(0), src(R::kSampler, 1, swizzle(3, 2, 1, 0))}),
      op(Opcode::kMov, {color, r(1)}),
  }), {0.8f, 0.6f, 0.4f, 0.2f}});

  // The translator's rule, which its header gives: any of the four components. Direct3D's reference names three.
  all.push_back({"texkill", plain_vertex_shader(), pixel_shader({
      op(Opcode::kMov, {rd(0), c(1)}),                                       // (2, 4, 0.125, -1): only w is negative
      op(Opcode::kTexKill, {rd(0)}),
      op(Opcode::kMov, {color, c(0)}),
  }), kClearColor});

  // Before model 3: outputs and inputs have fixed registers, the vertex shader's color is clamped,
  // and a texture coordinate's unwritten w is 1.
  const std::uint32_t t1 = src(R::kAddressOrTexture, 1), t2 = src(R::kAddressOrTexture, 2);
  all.push_back({"model 2 pair", shader(vs(2, 0), {
      dcl(dst(R::kInput, 0), 0),
      op(Opcode::kMov, {dst(R::kRasterOut, 0), src(R::kInput, 0)}),
      op(Opcode::kMov, {dst(R::kOutput, 1), c(2)}),                          // oT1 = (0.1, 0.2, 0.3, 0.4)
      op(Opcode::kMov, {dst(R::kOutput, 2, kMaskX | kMaskY), c(2)}),         // oT2 = (0.1, 0.2, 0, 1)
      op(Opcode::kMov, {dst(R::kAttributeOut, 0), c(1)}),                    // oD0 = (2, 4, 0.125, -1), clamped (1, 1, 0.125, 0)
  }), shader(ps(2, 0), {
      dcl(dst(R::kAddressOrTexture, 1), 0),
      dcl(dst(R::kAddressOrTexture, 2), 0),
      dcl(dst(R::kInput, 0), 0),
      op(Opcode::kAdd, {rd(0), t1, v0}),                                     // (1.1, 1.2, 0.425, 0.4)
      op(Opcode::kMul, {rd(0), r(0), c(0, kX)}),                             // (0.55, 0.6, 0.2125, 0.2)
      op(Opcode::kMad, {rd(0), t2, c(0, kY), r(0)}),                         // plus (0.025, 0.05, 0, 0.25)
      op(Opcode::kMov, {color, r(0)}),
  }), {0.575f, 0.65f, 0.2125f, 0.45f}});
  return all;
}

// What every case shares: the target, the vertices, the constants and the textures.
struct Scene {
  const spode::gpu::Gpu& gpu;
  wgpu::Texture target;
  wgpu::Buffer vertices;
  wgpu::BindGroupLayout constants_layout, textures_layout;
  wgpu::BindGroup constants, textures;
  wgpu::PipelineLayout layout;
};

wgpu::Buffer make_buffer(const spode::gpu::Gpu& gpu, const std::vector<float>& values, wgpu::BufferUsage usage) {
  wgpu::BufferDescriptor descriptor;
  descriptor.size = values.size() * sizeof(float);
  descriptor.usage = usage | wgpu::BufferUsage::CopyDst;
  wgpu::Buffer buffer = gpu.device.CreateBuffer(&descriptor);
  gpu.device.GetQueue().WriteBuffer(buffer, 0, values.data(), descriptor.size);
  return buffer;
}

wgpu::TextureView make_texture(const spode::gpu::Gpu& gpu, std::uint32_t size, std::uint32_t layers, const std::vector<std::uint8_t>& rgba) {
  wgpu::TextureDescriptor descriptor;
  descriptor.size = {size, size, layers};
  descriptor.format = wgpu::TextureFormat::RGBA8Unorm;
  descriptor.usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopyDst;
  const wgpu::Texture texture = gpu.device.CreateTexture(&descriptor);
  wgpu::TexelCopyTextureInfo destination;
  destination.texture = texture;
  wgpu::TexelCopyBufferLayout layout;
  layout.bytesPerRow = size * 4;
  layout.rowsPerImage = size;
  gpu.device.GetQueue().WriteTexture(&destination, rgba.data(), rgba.size(), &layout, &descriptor.size);
  wgpu::TextureViewDescriptor view;
  view.dimension = layers == 6 ? wgpu::TextureViewDimension::Cube : wgpu::TextureViewDimension::e2D;
  return texture.CreateView(&view);
}

Scene make_scene(const spode::gpu::Gpu& gpu) {
  Scene scene{gpu, {}, {}, {}, {}, {}, {}, {}};
  wgpu::TextureDescriptor target;
  target.size = {kSize, kSize, 1};
  target.format = wgpu::TextureFormat::RGBA8Unorm;
  target.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::CopySrc;
  scene.target = gpu.device.CreateTexture(&target);
  // One triangle that covers the target.
  scene.vertices = make_buffer(gpu, {-1, -1, 0, 1, 3, -1, 0, 1, -1, 3, 0, 1}, wgpu::BufferUsage::Vertex);

  std::vector<float> values(kVertexConstantCount * 4, 0.0f);
  for (const Constant& constant : kConstants) {
    for (unsigned i = 0; i < 4; ++i) values[constant.number * 4 + i] = constant.value[i];
  }
  const wgpu::Buffer vertex_constants = make_buffer(gpu, values, wgpu::BufferUsage::Uniform);
  values.resize(kPixelConstantCount * 4);
  const wgpu::Buffer pixel_constants = make_buffer(gpu, values, wgpu::BufferUsage::Uniform);
  // The places are the ones the translator's header gives.
  std::array<wgpu::BindGroupLayoutEntry, 2> constant_entries;
  constant_entries[0].binding = 0;
  constant_entries[0].visibility = wgpu::ShaderStage::Vertex;
  constant_entries[0].buffer.type = wgpu::BufferBindingType::Uniform;
  constant_entries[1].binding = 1;
  constant_entries[1].visibility = wgpu::ShaderStage::Fragment;
  constant_entries[1].buffer.type = wgpu::BufferBindingType::Uniform;
  wgpu::BindGroupLayoutDescriptor constants_layout;
  constants_layout.entryCount = constant_entries.size();
  constants_layout.entries = constant_entries.data();
  scene.constants_layout = gpu.device.CreateBindGroupLayout(&constants_layout);
  std::array<wgpu::BindGroupEntry, 2> constant_values;
  constant_values[0].binding = 0;
  constant_values[0].buffer = vertex_constants;
  constant_values[1].binding = 1;
  constant_values[1].buffer = pixel_constants;
  wgpu::BindGroupDescriptor constants;
  constants.layout = scene.constants_layout;
  constants.entryCount = constant_values.size();
  constants.entries = constant_values.data();
  scene.constants = gpu.device.CreateBindGroup(&constants);

  std::vector<std::uint8_t> cube(6 * 4, 0);
  for (unsigned face = 0; face < 6; ++face) cube[face * 4 + 3] = 255;
  std::copy(std::begin(kCubeFace), std::end(kCubeFace), cube.begin());
  const wgpu::Sampler sampler = gpu.device.CreateSampler();   // nearest texel, clamped
  std::array<wgpu::BindGroupLayoutEntry, 4> texture_entries;
  std::array<wgpu::BindGroupEntry, 4> texture_values;
  for (unsigned i = 0; i < 4; ++i) {
    texture_entries[i].binding = i;
    texture_entries[i].visibility = wgpu::ShaderStage::Fragment;
    texture_values[i].binding = i;
    if (i % 2 == 0) {
      texture_entries[i].texture.sampleType = wgpu::TextureSampleType::Float;
      texture_entries[i].texture.viewDimension = i == 0 ? wgpu::TextureViewDimension::e2D : wgpu::TextureViewDimension::Cube;
      texture_values[i].textureView = i == 0 ? make_texture(gpu, 2, 1, {std::begin(kTexture), std::end(kTexture)})
                                             : make_texture(gpu, 1, 6, cube);
    } else {
      texture_entries[i].sampler.type = wgpu::SamplerBindingType::Filtering;
      texture_values[i].sampler = sampler;
    }
  }
  wgpu::BindGroupLayoutDescriptor textures_layout;
  textures_layout.entryCount = texture_entries.size();
  textures_layout.entries = texture_entries.data();
  scene.textures_layout = gpu.device.CreateBindGroupLayout(&textures_layout);
  wgpu::BindGroupDescriptor textures;
  textures.layout = scene.textures_layout;
  textures.entryCount = texture_values.size();
  textures.entries = texture_values.data();
  scene.textures = gpu.device.CreateBindGroup(&textures);

  const std::array<wgpu::BindGroupLayout, 2> groups{scene.constants_layout, scene.textures_layout};
  wgpu::PipelineLayoutDescriptor layout;
  layout.bindGroupLayoutCount = groups.size();
  layout.bindGroupLayouts = groups.data();
  scene.layout = gpu.device.CreatePipelineLayout(&layout);
  return scene;
}

wgpu::ShaderModule compile(const spode::gpu::Gpu& gpu, const Bytes& bytecode) {
  const Translation translation = translate_to_wgsl(read_d3d9_shader(bytecode));
  wgpu::ShaderSourceWGSL wgsl;
  wgsl.code = wgpu::StringView(translation.wgsl);
  wgpu::ShaderModuleDescriptor descriptor;
  descriptor.nextInChain = &wgsl;
  return gpu.device.CreateShaderModule(&descriptor);
}

// Draws the triangle with the two shaders and returns the target's pixels.
std::vector<std::uint8_t> draw(const Scene& scene, const Case& test) {
  const wgpu::Device& device = scene.gpu.device;
  wgpu::VertexAttribute position;
  position.format = wgpu::VertexFormat::Float32x4;
  position.shaderLocation = 0;
  wgpu::VertexBufferLayout buffer;
  buffer.arrayStride = 16;
  buffer.attributeCount = 1;
  buffer.attributes = &position;
  wgpu::ColorTargetState target;
  target.format = wgpu::TextureFormat::RGBA8Unorm;
  wgpu::FragmentState fragment;
  fragment.module = compile(scene.gpu, test.pixel);
  fragment.targetCount = 1;
  fragment.targets = &target;
  wgpu::RenderPipelineDescriptor descriptor;
  descriptor.layout = scene.layout;
  descriptor.vertex.module = compile(scene.gpu, test.vertex);
  descriptor.vertex.bufferCount = 1;
  descriptor.vertex.buffers = &buffer;
  descriptor.fragment = &fragment;
  const wgpu::RenderPipeline pipeline = device.CreateRenderPipeline(&descriptor);

  wgpu::RenderPassColorAttachment attachment;
  attachment.view = scene.target.CreateView();
  attachment.loadOp = wgpu::LoadOp::Clear;
  attachment.storeOp = wgpu::StoreOp::Store;
  attachment.clearValue = {kClearColor[0], kClearColor[1], kClearColor[2], kClearColor[3]};
  wgpu::RenderPassDescriptor pass_descriptor;
  pass_descriptor.colorAttachmentCount = 1;
  pass_descriptor.colorAttachments = &attachment;
  wgpu::CommandEncoder encoder = device.CreateCommandEncoder();
  wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&pass_descriptor);
  pass.SetPipeline(pipeline);
  pass.SetBindGroup(0, scene.constants);
  pass.SetBindGroup(1, scene.textures);
  pass.SetVertexBuffer(0, scene.vertices);
  pass.Draw(3);
  pass.End();
  wgpu::CommandBuffer commands = encoder.Finish();
  device.GetQueue().Submit(1, &commands);
  return spode::gpu::read_rgba(scene.gpu, scene.target);
}

int run() {
  spode::gpu::GpuOptions options;
  options.software = true;
  const spode::gpu::Gpu gpu = spode::gpu::create_gpu(options);
  std::cout << "adapter: " << spode::gpu::describe_adapter(gpu.adapter) << '\n';
  const Scene scene = make_scene(gpu);
  int failed = 0;
  for (const Case& test : cases()) {
    const std::vector<std::uint8_t> pixels = draw(scene, test);
    // A channel is stored in 256 steps: allow one step for rounding.
    bool ok = pixels.size() == kSize * kSize * 4;
    for (std::size_t i = 0; ok && i < pixels.size(); ++i) {
      ok = std::abs(static_cast<float>(pixels[i]) - test.expected[i % 4] * 255.0f) <= 1.0f;
    }
    std::cout << (ok ? "ok    " : "FAIL  ") << test.name << ": drew (" << int{pixels[0]} << ", " << int{pixels[1]} << ", "
              << int{pixels[2]} << ", " << int{pixels[3]} << "), expected (" << test.expected[0] * 255.0f << ", "
              << test.expected[1] * 255.0f << ", " << test.expected[2] * 255.0f << ", " << test.expected[3] * 255.0f << ")\n";
    if (!ok) ++failed;
  }
  std::cout << (failed == 0 ? "RESULT: pass\n" : "RESULT: fail\n");
  return failed == 0 ? 0 : 1;
}

}  // namespace

int main() {
  try {
    return run();
  } catch (const std::exception& error) {
    std::cerr << "error: " << error.what() << '\n';
    return 1;
  }
}
