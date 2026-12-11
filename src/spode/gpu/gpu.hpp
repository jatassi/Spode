#pragma once

#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

#include <webgpu/webgpu_cpp.h>

namespace spode::gpu {

// A WebGPU instance, the adapter chosen from it and a device on that adapter.
struct Gpu {
  wgpu::Instance instance;
  // The surface that SurfaceFactory made, or null.
  wgpu::Surface surface;
  wgpu::Adapter adapter;
  wgpu::Device device;
};

struct GpuOptions {
  // Only accept an adapter that renders on the CPU (for example Mesa's
  // lavapipe), so that every machine draws the same image.
  bool software = false;
};

// Makes the surface of a window, which has to exist before the adapter is chosen.
using SurfaceFactory = std::function<wgpu::Surface(const wgpu::Instance&)>;

// Makes an instance, picks an adapter and makes a device on it. If
// `make_surface` is given, the adapter is one that can present to the surface it
// returns. Throws std::runtime_error, with the reason, if there is no fitting
// adapter or the device cannot be made. A validation error on the device ends
// the program with the message, since it is a bug in Spode.
Gpu create_gpu(const GpuOptions& options = {}, const SurfaceFactory& make_surface = nullptr);

// The adapter's name, driver and kind on one line, for logs.
std::string describe_adapter(const wgpu::Adapter& adapter);

// True if the adapter renders on the CPU.
bool is_software_adapter(const wgpu::Adapter& adapter);

// Copies a whole RGBA8Unorm texture, which must have the CopySrc usage, back
// from the GPU: four bytes a pixel (red, green, blue, alpha), rows from the
// top. Throws std::runtime_error if the texture has another format or the copy
// fails.
std::vector<std::uint8_t> read_rgba(const Gpu& gpu, const wgpu::Texture& texture);

// Compiles two WGSL modules, each with an entry point `main`, and joins them
// in a render pipeline that draws to one RGBA8Unorm target. The vertex stage
// gets a vec4f vertex attribute at each of `vertex_locations`. Returns what
// WebGPU objected to first, or an empty string if the pipeline is valid.
std::string pipeline_errors(const Gpu& gpu, const std::string& vertex_wgsl, const std::string& fragment_wgsl,
                            std::span<const std::uint32_t> vertex_locations);

}  // namespace spode::gpu
