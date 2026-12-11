// Draws one triangle off screen on a software adapter and compares the image
// with a reference PNG.
//
// Usage: spode_triangle_test <reference.png> <actual.png>
// The image drawn is always written to <actual.png>. To accept a deliberate
// change, copy that file over the reference.

#include <cstdlib>
#include <exception>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

#include "spode/formats/png.hpp"
#include "spode/gpu/gpu.hpp"

namespace {

constexpr std::uint32_t kWidth = 256;
constexpr std::uint32_t kHeight = 256;
// Software adapters of different versions may round a blended color
// differently, so a channel may be off by this much and no more.
constexpr int kChannelTolerance = 2;

constexpr char kShader[] = R"(
struct Corner {
  @builtin(position) position: vec4f,
  @location(0) color: vec3f,
}

@vertex fn vertex(@builtin(vertex_index) index: u32) -> Corner {
  const positions = array(vec2f(0.0, 0.75), vec2f(-0.75, -0.75), vec2f(0.75, -0.75));
  const colors = array(vec3f(1.0, 0.0, 0.0), vec3f(0.0, 1.0, 0.0), vec3f(0.0, 0.0, 1.0));
  return Corner(vec4f(positions[index], 0.0, 1.0), colors[index]);
}

@fragment fn fragment(corner: Corner) -> @location(0) vec4f {
  return vec4f(corner.color, 1.0);
}
)";

std::vector<std::uint8_t> draw_triangle(const spode::gpu::Gpu& gpu) {
  wgpu::TextureDescriptor texture_descriptor;
  texture_descriptor.size = {kWidth, kHeight, 1};
  texture_descriptor.format = wgpu::TextureFormat::RGBA8Unorm;
  texture_descriptor.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::CopySrc;
  wgpu::Texture texture = gpu.device.CreateTexture(&texture_descriptor);

  wgpu::ShaderSourceWGSL wgsl;
  wgsl.code = kShader;
  wgpu::ShaderModuleDescriptor shader_descriptor;
  shader_descriptor.nextInChain = &wgsl;
  wgpu::ShaderModule shader = gpu.device.CreateShaderModule(&shader_descriptor);

  wgpu::ColorTargetState target;
  target.format = texture_descriptor.format;
  wgpu::FragmentState fragment;
  fragment.module = shader;
  fragment.targetCount = 1;
  fragment.targets = &target;
  wgpu::RenderPipelineDescriptor pipeline_descriptor;
  pipeline_descriptor.vertex.module = shader;
  pipeline_descriptor.fragment = &fragment;
  wgpu::RenderPipeline pipeline = gpu.device.CreateRenderPipeline(&pipeline_descriptor);

  wgpu::RenderPassColorAttachment attachment;
  attachment.view = texture.CreateView();
  attachment.loadOp = wgpu::LoadOp::Clear;
  attachment.storeOp = wgpu::StoreOp::Store;
  attachment.clearValue = {0.1, 0.1, 0.2, 1.0};
  wgpu::RenderPassDescriptor pass_descriptor;
  pass_descriptor.colorAttachmentCount = 1;
  pass_descriptor.colorAttachments = &attachment;

  wgpu::CommandEncoder encoder = gpu.device.CreateCommandEncoder();
  wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&pass_descriptor);
  pass.SetPipeline(pipeline);
  pass.Draw(3);
  pass.End();
  wgpu::CommandBuffer commands = encoder.Finish();
  gpu.device.GetQueue().Submit(1, &commands);

  return spode::gpu::read_rgba(gpu, texture);
}

int run(const std::string& reference_path, const std::string& actual_path) {
  spode::gpu::GpuOptions options;
  options.software = true;
  const spode::gpu::Gpu gpu = spode::gpu::create_gpu(options);
  std::cout << "adapter: " << spode::gpu::describe_adapter(gpu.adapter) << '\n';
  if (!spode::gpu::is_software_adapter(gpu.adapter)) {
    std::cerr << "the adapter is not a software adapter\n";
    return 1;
  }

  spode::formats::PngImage actual;
  actual.width = kWidth;
  actual.height = kHeight;
  actual.rgba = draw_triangle(gpu);
  const std::vector<std::uint8_t> actual_file = spode::formats::write_png(actual);
  std::ofstream actual_stream(actual_path, std::ios::binary);
  actual_stream.write(reinterpret_cast<const char*>(actual_file.data()),
                      static_cast<std::streamsize>(actual_file.size()));
  actual_stream.close();
  if (!actual_stream) {
    std::cerr << "cannot write the image drawn to " << actual_path << '\n';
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
  int largest_difference = 0;
  for (std::size_t pixel = 0; pixel < actual.rgba.size() / 4; ++pixel) {
    bool differs = false;
    for (std::size_t channel = 0; channel < 4; ++channel) {
      const int difference = std::abs(int{actual.rgba[pixel * 4 + channel]} - int{reference.rgba[pixel * 4 + channel]});
      if (difference > largest_difference) largest_difference = difference;
      if (difference > kChannelTolerance) differs = true;
    }
    if (differs) ++differing_pixels;
  }
  std::cout << "largest channel difference: " << largest_difference << " (allowed: " << kChannelTolerance << ")\n"
            << "pixels over the allowance: " << differing_pixels << " of " << kWidth * kHeight << '\n';
  if (differing_pixels != 0) {
    std::cerr << "the image drawn does not match the reference; it is at " << actual_path << '\n';
    return 1;
  }
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "usage: spode_triangle_test <reference.png> <actual.png>\n";
    return 2;
  }
  try {
    return run(argv[1], argv[2]);
  } catch (const std::exception& error) {
    std::cerr << "error: " << error.what() << '\n';
    return 1;
  }
}
