#include "spode/gpu/gpu.hpp"

#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <stdexcept>

#include <dawn/native/DawnNative.h>

namespace spode::gpu {
namespace {

constexpr std::uint64_t kNoTimeout = std::numeric_limits<std::uint64_t>::max();

std::string to_string(wgpu::StringView text) { return std::string(std::string_view(text)); }

// Blocks until `future` completes; its callback has run when this returns.
void wait(const wgpu::Instance& instance, wgpu::Future future) {
  if (instance.WaitAny(future, kNoTimeout) != wgpu::WaitStatus::Success) {
    throw std::runtime_error("waiting for the GPU failed");
  }
}

}  // namespace

Gpu create_gpu(const GpuOptions& options, const SurfaceFactory& make_surface) {
  // Waiting on a future with a timeout is an instance feature that must be asked for.
  static constexpr wgpu::InstanceFeatureName kTimedWaitAny = wgpu::InstanceFeatureName::TimedWaitAny;
  wgpu::InstanceDescriptor instance_descriptor;
  instance_descriptor.requiredFeatureCount = 1;
  instance_descriptor.requiredFeatures = &kTimedWaitAny;
  // Dawn's own instance class is used because it can list every adapter, which
  // WebGPU itself cannot, and that is the only way to insist on a software one:
  // WebGPU's "fallback adapter" option makes Dawn accept nothing but SwiftShader.
  const dawn::native::Instance native_instance(&instance_descriptor);
  Gpu gpu;
  gpu.instance = wgpu::Instance(native_instance.Get());
  if (gpu.instance == nullptr) throw std::runtime_error("could not create a WebGPU instance");
  if (make_surface) gpu.surface = make_surface(gpu.instance);

  wgpu::RequestAdapterOptions adapter_options;
  adapter_options.compatibleSurface = gpu.surface;
  for (const dawn::native::Adapter& candidate : native_instance.EnumerateAdapters(&adapter_options)) {
    wgpu::Adapter adapter(candidate.Get());
    if (!options.software || is_software_adapter(adapter)) {
      gpu.adapter = std::move(adapter);
      break;
    }
  }
  if (gpu.adapter == nullptr) {
    throw std::runtime_error(options.software ? "no software adapter (on Linux, install Mesa's lavapipe Vulkan driver)"
                                              : "no adapter");
  }

  std::string error;
  wgpu::DeviceDescriptor device_descriptor;
  device_descriptor.SetUncapturedErrorCallback(
      [](const wgpu::Device&, wgpu::ErrorType, wgpu::StringView message) {
        std::cerr << "WebGPU error: " << std::string_view(message) << '\n';
        std::abort();
      });
  wait(gpu.instance, gpu.adapter.RequestDevice(
                         &device_descriptor, wgpu::CallbackMode::WaitAnyOnly,
                         [&](wgpu::RequestDeviceStatus status, wgpu::Device device, wgpu::StringView message) {
                           if (status == wgpu::RequestDeviceStatus::Success) {
                             gpu.device = std::move(device);
                           } else {
                             error = to_string(message);
                           }
                         }));
  if (gpu.device == nullptr) throw std::runtime_error("could not create a device: " + error);
  return gpu;
}

std::string describe_adapter(const wgpu::Adapter& adapter) {
  wgpu::AdapterInfo info;
  adapter.GetInfo(&info);
  return to_string(info.device) + " (" + to_string(info.description) + ")" +
         (info.adapterType == wgpu::AdapterType::CPU ? ", software" : "");
}

bool is_software_adapter(const wgpu::Adapter& adapter) {
  wgpu::AdapterInfo info;
  adapter.GetInfo(&info);
  return info.adapterType == wgpu::AdapterType::CPU;
}

std::vector<std::uint8_t> read_rgba(const Gpu& gpu, const wgpu::Texture& texture) {
  if (texture.GetFormat() != wgpu::TextureFormat::RGBA8Unorm) {
    throw std::runtime_error("read_rgba() only reads RGBA8Unorm textures");
  }
  const std::uint32_t width = texture.GetWidth();
  const std::uint32_t height = texture.GetHeight();
  // Rows in a buffer that a texture is copied to start at multiples of 256 bytes.
  const std::uint32_t stride = (width * 4 + 255) / 256 * 256;

  wgpu::BufferDescriptor buffer_descriptor;
  buffer_descriptor.size = std::uint64_t{stride} * height;
  buffer_descriptor.usage = wgpu::BufferUsage::CopyDst | wgpu::BufferUsage::MapRead;
  wgpu::Buffer buffer = gpu.device.CreateBuffer(&buffer_descriptor);

  wgpu::TexelCopyTextureInfo source;
  source.texture = texture;
  wgpu::TexelCopyBufferInfo destination;
  destination.buffer = buffer;
  destination.layout.bytesPerRow = stride;
  destination.layout.rowsPerImage = height;
  const wgpu::Extent3D size{width, height, 1};
  wgpu::CommandEncoder encoder = gpu.device.CreateCommandEncoder();
  encoder.CopyTextureToBuffer(&source, &destination, &size);
  wgpu::CommandBuffer commands = encoder.Finish();
  gpu.device.GetQueue().Submit(1, &commands);

  std::string error;
  bool mapped = false;
  wait(gpu.instance, buffer.MapAsync(wgpu::MapMode::Read, 0, buffer_descriptor.size, wgpu::CallbackMode::WaitAnyOnly,
                                     [&](wgpu::MapAsyncStatus status, wgpu::StringView message) {
                                       mapped = status == wgpu::MapAsyncStatus::Success;
                                       if (!mapped) error = to_string(message);
                                     }));
  if (!mapped) throw std::runtime_error("could not read the texture back: " + error);

  const auto* rows = static_cast<const std::uint8_t*>(buffer.GetConstMappedRange());
  std::vector<std::uint8_t> rgba(std::size_t{width} * height * 4);
  for (std::uint32_t y = 0; y < height; ++y) {
    std::memcpy(rgba.data() + std::size_t{y} * width * 4, rows + std::size_t{y} * stride, std::size_t{width} * 4);
  }
  buffer.Unmap();
  return rgba;
}

std::string pipeline_errors(const Gpu& gpu, const std::string& vertex_wgsl, const std::string& fragment_wgsl,
                            std::span<const std::uint32_t> vertex_locations) {
  const auto compile = [&](const std::string& wgsl) {
    wgpu::ShaderSourceWGSL source;
    source.code = wgpu::StringView(wgsl);
    wgpu::ShaderModuleDescriptor descriptor;
    descriptor.nextInChain = &source;
    return gpu.device.CreateShaderModule(&descriptor);
  };
  // Inside an error scope an error comes here and not to the callback that ends the program.
  gpu.device.PushErrorScope(wgpu::ErrorFilter::Validation);

  std::vector<wgpu::VertexAttribute> attributes(vertex_locations.size());
  for (std::size_t i = 0; i < attributes.size(); ++i) {
    attributes[i].format = wgpu::VertexFormat::Float32x4;
    attributes[i].offset = 16 * i;
    attributes[i].shaderLocation = vertex_locations[i];
  }
  wgpu::VertexBufferLayout buffer;
  buffer.arrayStride = 16 * attributes.size();
  buffer.attributeCount = attributes.size();
  buffer.attributes = attributes.data();
  wgpu::ColorTargetState target;
  target.format = wgpu::TextureFormat::RGBA8Unorm;
  wgpu::FragmentState fragment;
  fragment.module = compile(fragment_wgsl);
  fragment.targetCount = 1;
  fragment.targets = &target;
  wgpu::RenderPipelineDescriptor descriptor;
  descriptor.vertex.module = compile(vertex_wgsl);
  if (!attributes.empty()) {
    descriptor.vertex.bufferCount = 1;
    descriptor.vertex.buffers = &buffer;
  }
  descriptor.fragment = &fragment;
  const wgpu::RenderPipeline pipeline = gpu.device.CreateRenderPipeline(&descriptor);

  std::string error;
  wait(gpu.instance, gpu.device.PopErrorScope(wgpu::CallbackMode::WaitAnyOnly,
                                              [&](wgpu::PopErrorScopeStatus status, wgpu::ErrorType type, wgpu::StringView message) {
                                                if (status != wgpu::PopErrorScopeStatus::Success) {
                                                  error = "the error scope was lost";
                                                } else if (type != wgpu::ErrorType::NoError) {
                                                  error = to_string(message);
                                                  if (error.empty()) error = "an error with no message";
                                                }
                                              }));
  return error;
}

}  // namespace spode::gpu
