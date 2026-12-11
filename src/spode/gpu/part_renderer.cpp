#include "spode/gpu/part_renderer.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <stdexcept>

namespace spode::gpu {
namespace {

using Vec3 = std::array<float, 3>;

Vec3 operator-(const Vec3& a, const Vec3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Vec3 operator+(const Vec3& a, const Vec3& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
Vec3 operator*(const Vec3& a, float s) { return {a[0] * s, a[1] * s, a[2] * s}; }
float dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec3 cross(const Vec3& a, const Vec3& b) {
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
Vec3 normalized(const Vec3& a) { return a * (1.0f / std::sqrt(dot(a, a))); }

constexpr float kHalfFieldOfView = 0.3f;  // radians, up and down from the middle of the picture
constexpr float kMaxPitch = 1.5533f;      // 89 degrees
constexpr wgpu::TextureFormat kDepthFormat = wgpu::TextureFormat::Depth32Float;

// What the shader is given besides the vertices; laid out as the Uniforms
// structure in the shader.
struct Uniforms {
  std::array<float, 16> model_to_clip;  // column-major, as WGSL stores a matrix
  std::array<float, 3> to_light;
  float lit;  // 1 to light the part by its normals, 0 if it has none
};

constexpr char kShader[] = R"(
struct Uniforms {
  model_to_clip: mat4x4f,
  to_light: vec3f,
  lit: f32,
}
@group(0) @binding(0) var<uniform> uniforms: Uniforms;
@group(0) @binding(1) var colors: texture_2d<f32>;
@group(0) @binding(2) var colors_sampler: sampler;

struct Corner {
  @builtin(position) position: vec4f,
  @location(0) normal: vec3f,
  @location(1) uv: vec2f,
}

@vertex fn vertex(@location(0) position: vec3f, @location(1) normal: vec3f, @location(2) uv: vec2f) -> Corner {
  return Corner(uniforms.model_to_clip * vec4f(position, 1.0), normal, uv);
}

@fragment fn fragment(corner: Corner) -> @location(0) vec4f {
  let color = textureSample(colors, colors_sampler, corner.uv).rgb;
  // A third of the light comes from everywhere, the rest from one direction.
  let facing = max(dot(normalize(corner.normal), uniforms.to_light), 0.0);
  let light = mix(1.0, 0.35 + 0.65 * facing, uniforms.lit);
  return vec4f(color * light, 1.0);
}
)";

template <typename T>
wgpu::Buffer make_buffer(const wgpu::Device& device, const std::vector<T>& data, wgpu::BufferUsage usage) {
  wgpu::BufferDescriptor descriptor;
  // A buffer's size is a multiple of 4, and at least that for one with nothing to hold.
  descriptor.size = std::max<std::uint64_t>(4, (data.size() * sizeof(T) + 3) / 4 * 4);
  descriptor.usage = usage | wgpu::BufferUsage::CopyDst;
  wgpu::Buffer buffer = device.CreateBuffer(&descriptor);
  if (!data.empty()) device.GetQueue().WriteBuffer(buffer, 0, data.data(), data.size() * sizeof(T));
  return buffer;
}

}  // namespace

PartCamera part_camera(const assets::PartMesh& mesh, const PartView& view, float aspect) {
  Vec3 low{}, high{};
  for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
    for (std::size_t axis = 0; axis < 3; ++axis) {
      const float value = mesh.vertices[i].position[axis];
      low[axis] = i == 0 ? value : std::min(low[axis], value);
      high[axis] = i == 0 ? value : std::max(high[axis], value);
    }
  }
  const Vec3 middle = (low + high) * 0.5f;
  // The ball around the bounding box, or a small one for a part with no size.
  const float radius = std::max(std::sqrt(dot(high - low, high - low)) * 0.5f, 1e-6f);
  // Far enough for the ball to fit between the top and bottom of the picture,
  // and between its sides if it is taller than wide, with a little room.
  const float fit = std::sin(std::atan(std::tan(kHalfFieldOfView) * std::min(aspect, 1.0f)));
  const float distance = radius / fit * 1.05f;

  const float pitch = std::clamp(view.pitch, -kMaxPitch, kMaxPitch);
  const Vec3 from_middle{std::cos(pitch) * std::cos(view.yaw), std::cos(pitch) * std::sin(view.yaw), std::sin(pitch)};
  const Vec3 eye = middle + from_middle * distance;
  const Vec3 forward = from_middle * -1.0f;
  const Vec3 right = normalized(cross(forward, {0, 0, 1}));
  const Vec3 up = cross(right, forward);

  const float near = distance - radius, far = distance + radius;
  const float y_scale = 1.0f / std::tan(kHalfFieldOfView), x_scale = y_scale / aspect;
  // Depth is 0 at `near` and 1 at `far`, for a point `along` in front of the eye.
  const float depth_scale = far / (far - near), depth_offset = -near * far / (far - near);
  PartCamera camera;
  const auto row = [&](std::size_t index, const Vec3& axis, float scale, float offset) {
    for (std::size_t i = 0; i < 3; ++i) camera.model_to_clip[index * 4 + i] = axis[i] * scale;
    camera.model_to_clip[index * 4 + 3] = -dot(axis, eye) * scale + offset;
  };
  row(0, right, x_scale, 0);
  row(1, up, y_scale, 0);
  row(2, forward, depth_scale, depth_offset);
  row(3, forward, 1, 0);
  camera.to_light = normalized(from_middle + up * 0.6f - right * 0.6f);
  return camera;
}

PartRenderer::PartRenderer(const Gpu& gpu, const assets::PartMesh& mesh, const formats::RgbaImage* texture,
                           wgpu::TextureFormat target_format)
    : device_(gpu.device), mesh_(mesh), index_count_(static_cast<std::uint32_t>(mesh.indices.size())) {
  static_assert(sizeof(assets::PartVertex) == 32, "the vertex layout below assumes eight floats and no padding");
  vertices_ = make_buffer(device_, mesh.vertices, wgpu::BufferUsage::Vertex);
  indices_ = make_buffer(device_, mesh.indices, wgpu::BufferUsage::Index);
  wgpu::BufferDescriptor uniforms_descriptor;
  uniforms_descriptor.size = sizeof(Uniforms);
  uniforms_descriptor.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
  uniforms_ = device_.CreateBuffer(&uniforms_descriptor);

  // Without a texture, one gray pixel stands in for it.
  formats::RgbaImage gray;
  gray.width = gray.height = 1;
  gray.rgba = {190, 190, 190, 255};
  const formats::RgbaImage& image = texture != nullptr ? *texture : gray;
  if (image.width == 0 || image.height == 0 || image.rgba.size() != std::size_t{image.width} * image.height * 4) {
    throw std::invalid_argument("the texture's pixels do not fit its size");
  }
  wgpu::TextureDescriptor texture_descriptor;
  texture_descriptor.size = {image.width, image.height, 1};
  texture_descriptor.format = wgpu::TextureFormat::RGBA8Unorm;
  texture_descriptor.usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopyDst;
  const wgpu::Texture colors = device_.CreateTexture(&texture_descriptor);
  wgpu::TexelCopyTextureInfo destination;
  destination.texture = colors;
  wgpu::TexelCopyBufferLayout layout;
  layout.bytesPerRow = image.width * 4;
  layout.rowsPerImage = image.height;
  device_.GetQueue().WriteTexture(&destination, image.rgba.data(), image.rgba.size(), &layout, &texture_descriptor.size);
  wgpu::SamplerDescriptor sampler_descriptor;
  sampler_descriptor.addressModeU = sampler_descriptor.addressModeV = wgpu::AddressMode::Repeat;
  sampler_descriptor.magFilter = sampler_descriptor.minFilter = wgpu::FilterMode::Linear;
  const wgpu::Sampler sampler = device_.CreateSampler(&sampler_descriptor);

  wgpu::ShaderSourceWGSL wgsl;
  wgsl.code = kShader;
  wgpu::ShaderModuleDescriptor shader_descriptor;
  shader_descriptor.nextInChain = &wgsl;
  const wgpu::ShaderModule shader = device_.CreateShaderModule(&shader_descriptor);

  std::array<wgpu::VertexAttribute, 3> attributes;
  attributes[0].format = wgpu::VertexFormat::Float32x3;
  attributes[0].offset = offsetof(assets::PartVertex, position);
  attributes[0].shaderLocation = 0;
  attributes[1].format = wgpu::VertexFormat::Float32x3;
  attributes[1].offset = offsetof(assets::PartVertex, normal);
  attributes[1].shaderLocation = 1;
  attributes[2].format = wgpu::VertexFormat::Float32x2;
  attributes[2].offset = offsetof(assets::PartVertex, uv);
  attributes[2].shaderLocation = 2;
  wgpu::VertexBufferLayout vertex_layout;
  vertex_layout.arrayStride = sizeof(assets::PartVertex);
  vertex_layout.attributeCount = attributes.size();
  vertex_layout.attributes = attributes.data();

  wgpu::ColorTargetState target;
  target.format = target_format;
  wgpu::FragmentState fragment;
  fragment.module = shader;
  fragment.targetCount = 1;
  fragment.targets = &target;
  wgpu::DepthStencilState depth;
  depth.format = kDepthFormat;
  depth.depthWriteEnabled = true;
  depth.depthCompare = wgpu::CompareFunction::Less;
  wgpu::RenderPipelineDescriptor pipeline_descriptor;
  pipeline_descriptor.vertex.module = shader;
  pipeline_descriptor.vertex.bufferCount = 1;
  pipeline_descriptor.vertex.buffers = &vertex_layout;
  pipeline_descriptor.primitive.cullMode = wgpu::CullMode::None;
  pipeline_descriptor.depthStencil = &depth;
  pipeline_descriptor.fragment = &fragment;
  pipeline_ = device_.CreateRenderPipeline(&pipeline_descriptor);

  std::array<wgpu::BindGroupEntry, 3> entries;
  entries[0].binding = 0;
  entries[0].buffer = uniforms_;
  entries[0].size = sizeof(Uniforms);
  entries[1].binding = 1;
  entries[1].textureView = colors.CreateView();
  entries[2].binding = 2;
  entries[2].sampler = sampler;
  wgpu::BindGroupDescriptor bind_group_descriptor;
  bind_group_descriptor.layout = pipeline_.GetBindGroupLayout(0);
  bind_group_descriptor.entryCount = entries.size();
  bind_group_descriptor.entries = entries.data();
  bind_group_ = device_.CreateBindGroup(&bind_group_descriptor);
}

void PartRenderer::draw(const wgpu::TextureView& target, std::uint32_t width, std::uint32_t height, const PartView& view) {
  if (depth_ == nullptr || depth_.GetWidth() != width || depth_.GetHeight() != height) {
    wgpu::TextureDescriptor depth_descriptor;
    depth_descriptor.size = {width, height, 1};
    depth_descriptor.format = kDepthFormat;
    depth_descriptor.usage = wgpu::TextureUsage::RenderAttachment;
    depth_ = device_.CreateTexture(&depth_descriptor);
  }
  const PartCamera camera = part_camera(mesh_, view, static_cast<float>(width) / static_cast<float>(height));
  Uniforms uniforms;
  for (std::size_t row = 0; row < 4; ++row) {
    for (std::size_t column = 0; column < 4; ++column) uniforms.model_to_clip[column * 4 + row] = camera.model_to_clip[row * 4 + column];
  }
  uniforms.to_light = camera.to_light;
  uniforms.lit = mesh_.has_normals ? 1.0f : 0.0f;
  device_.GetQueue().WriteBuffer(uniforms_, 0, &uniforms, sizeof uniforms);

  wgpu::RenderPassColorAttachment color;
  color.view = target;
  color.loadOp = wgpu::LoadOp::Clear;
  color.storeOp = wgpu::StoreOp::Store;
  color.clearValue = {0.16, 0.18, 0.22, 1.0};
  wgpu::RenderPassDepthStencilAttachment depth;
  depth.view = depth_.CreateView();
  depth.depthLoadOp = wgpu::LoadOp::Clear;
  depth.depthStoreOp = wgpu::StoreOp::Discard;
  depth.depthClearValue = 1.0f;
  wgpu::RenderPassDescriptor pass_descriptor;
  pass_descriptor.colorAttachmentCount = 1;
  pass_descriptor.colorAttachments = &color;
  pass_descriptor.depthStencilAttachment = &depth;
  wgpu::CommandEncoder encoder = device_.CreateCommandEncoder();
  wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&pass_descriptor);
  if (index_count_ != 0) {
    pass.SetPipeline(pipeline_);
    pass.SetBindGroup(0, bind_group_);
    pass.SetVertexBuffer(0, vertices_);
    pass.SetIndexBuffer(indices_, wgpu::IndexFormat::Uint32);
    pass.DrawIndexed(index_count_);
  }
  pass.End();
  wgpu::CommandBuffer commands = encoder.Finish();
  device_.GetQueue().Submit(1, &commands);
}

std::vector<std::uint8_t> render_part(const Gpu& gpu, const assets::PartMesh& mesh, const formats::RgbaImage* texture,
                                      std::uint32_t width, std::uint32_t height, const PartView& view) {
  wgpu::TextureDescriptor descriptor;
  descriptor.size = {width, height, 1};
  descriptor.format = wgpu::TextureFormat::RGBA8Unorm;
  descriptor.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::CopySrc;
  const wgpu::Texture target = gpu.device.CreateTexture(&descriptor);
  PartRenderer renderer(gpu, mesh, texture, descriptor.format);
  renderer.draw(target.CreateView(), width, height, view);
  return read_rgba(gpu, target);
}

}  // namespace spode::gpu
