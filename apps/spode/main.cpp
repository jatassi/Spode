// The game executable. For now it opens a window and clears it every frame.
//
// Usage: spode [--version] [--software] [--frames <n>]
//   --version     print the version and exit
//   --software    render on the CPU (a software adapter) instead of a GPU
//   --frames <n>  exit after presenting n frames instead of running until closed

#include <cstdint>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

#include <SDL3/SDL.h>

#include "spode/gpu/gpu.hpp"
#include "spode/version.hpp"

namespace {

[[noreturn]] void fail_sdl(const std::string& what) { throw std::runtime_error(what + ": " + SDL_GetError()); }

// Makes the WebGPU surface of an SDL window. Only X11 windows are covered so far.
wgpu::Surface make_surface(const wgpu::Instance& instance, SDL_Window* window) {
  const SDL_PropertiesID properties = SDL_GetWindowProperties(window);
  wgpu::SurfaceSourceXlibWindow source;
  source.display = SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, nullptr);
  source.window = static_cast<std::uint64_t>(SDL_GetNumberProperty(properties, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0));
  if (source.display == nullptr || source.window == 0) {
    throw std::runtime_error(std::string("the window is not an X11 window (SDL video driver: ") +
                             SDL_GetCurrentVideoDriver() + ")");
  }
  wgpu::SurfaceDescriptor descriptor;
  descriptor.nextInChain = &source;
  return instance.CreateSurface(&descriptor);
}

// Sets the surface up for the window's current size in pixels.
void configure(const spode::gpu::Gpu& gpu, SDL_Window* window, wgpu::TextureFormat format) {
  int width = 0;
  int height = 0;
  if (!SDL_GetWindowSizeInPixels(window, &width, &height)) fail_sdl("could not get the window size");
  wgpu::SurfaceConfiguration configuration;
  configuration.device = gpu.device;
  configuration.format = format;
  configuration.width = static_cast<std::uint32_t>(width);
  configuration.height = static_cast<std::uint32_t>(height);
  configuration.presentMode = wgpu::PresentMode::Fifo;
  gpu.surface.Configure(&configuration);
}

// Clears the window's next image and presents it. Returns false if there was no
// image to draw to this time, after setting the surface up again.
bool draw_frame(const spode::gpu::Gpu& gpu, SDL_Window* window, wgpu::TextureFormat format) {
  wgpu::SurfaceTexture target;
  gpu.surface.GetCurrentTexture(&target);
  if (target.status != wgpu::SurfaceGetCurrentTextureStatus::SuccessOptimal &&
      target.status != wgpu::SurfaceGetCurrentTextureStatus::SuccessSuboptimal) {
    configure(gpu, window, format);
    return false;
  }

  wgpu::RenderPassColorAttachment attachment;
  attachment.view = target.texture.CreateView();
  attachment.loadOp = wgpu::LoadOp::Clear;
  attachment.storeOp = wgpu::StoreOp::Store;
  attachment.clearValue = {0.05, 0.25, 0.45, 1.0};
  wgpu::RenderPassDescriptor pass_descriptor;
  pass_descriptor.colorAttachmentCount = 1;
  pass_descriptor.colorAttachments = &attachment;
  wgpu::CommandEncoder encoder = gpu.device.CreateCommandEncoder();
  encoder.BeginRenderPass(&pass_descriptor).End();
  wgpu::CommandBuffer commands = encoder.Finish();
  gpu.device.GetQueue().Submit(1, &commands);
  if (gpu.surface.Present() != wgpu::Status::Success) throw std::runtime_error("could not present a frame");
  return true;
}

void run(bool software, long frame_limit) {
  // Surfaces are only made for X11 windows so far, so ask SDL for X11 even where
  // it would pick Wayland. The SDL_VIDEO_DRIVER environment variable still wins.
  SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "x11");
  if (!SDL_Init(SDL_INIT_VIDEO)) fail_sdl("could not start SDL");
  SDL_Window* window = SDL_CreateWindow("Spode", 1280, 720, SDL_WINDOW_RESIZABLE);
  if (window == nullptr) fail_sdl("could not open a window");

  {
    spode::gpu::GpuOptions options;
    options.software = software;
    const spode::gpu::Gpu gpu =
        spode::gpu::create_gpu(options, [&](const wgpu::Instance& instance) { return make_surface(instance, window); });
    std::cout << "adapter: " << spode::gpu::describe_adapter(gpu.adapter) << '\n';

    wgpu::SurfaceCapabilities capabilities;
    if (gpu.surface.GetCapabilities(gpu.adapter, &capabilities) != wgpu::Status::Success ||
        capabilities.formatCount == 0) {
      throw std::runtime_error("the adapter cannot present to the window");
    }
    const wgpu::TextureFormat format = capabilities.formats[0];
    configure(gpu, window, format);

    long frames = 0;
    for (bool running = true; running && (frame_limit < 0 || frames < frame_limit);) {
      SDL_Event event;
      while (SDL_PollEvent(&event)) {
        if (event.type == SDL_EVENT_QUIT) running = false;
        if (event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) configure(gpu, window, format);
      }
      if (draw_frame(gpu, window, format)) ++frames;
    }
    std::cout << "frames presented: " << frames << '\n';
    gpu.surface.Unconfigure();
  }
  SDL_DestroyWindow(window);
  SDL_Quit();
}

}  // namespace

int main(int argc, char** argv) {
  bool software = false;
  long frame_limit = -1;
  for (int i = 1; i < argc; ++i) {
    const std::string_view argument = argv[i];
    if (argument == "--version") {
      std::cout << "Spode " << spode::version() << '\n';
      return 0;
    } else if (argument == "--software") {
      software = true;
    } else if (argument == "--frames" && i + 1 < argc) {
      char* end = nullptr;
      frame_limit = std::strtol(argv[++i], &end, 10);
      if (*end != '\0' || frame_limit < 0) frame_limit = -2;
    } else {
      frame_limit = -2;
    }
    if (frame_limit == -2) {
      std::cerr << "usage: spode [--version] [--software] [--frames <n>]\n";
      return 2;
    }
  }
  try {
    run(software, frame_limit);
  } catch (const std::exception& error) {
    std::cerr << "error: " << error.what() << '\n';
    return 1;
  }
  return 0;
}
