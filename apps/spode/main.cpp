// The game executable. For now it opens a window and clears it every frame, or
// shows one part of the original game's creators.
//
// Usage: spode [--version] [--software] [--frames <n>]
//        spode view-part <install> <name> [--software] [--frames <n>]
//                        [--yaw <degrees>] [--pitch <degrees>] [--image <file.png>]
//   --version     print the version and exit
//   --software    render on the CPU (a software adapter) instead of a GPU
//   --frames <n>  exit after presenting n frames instead of running until closed
//
// view-part draws the part called <name> (see find_part() for the forms a name
// can take) from the packages under the folder <install>. Dragging with the
// left mouse button turns the part.
//   --yaw, --pitch  where the camera starts: degrees around the part and above
//                   the horizontal (300 and 15 if not given)
//   --image         draw one picture of 1024 by 768 pixels into a PNG file
//                   instead of opening a window; always on a software adapter

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <SDL3/SDL.h>

#include "spode/assets/packages.hpp"
#include "spode/assets/part.hpp"
#include "spode/formats/png.hpp"
#include "spode/gpu/gpu.hpp"
#include "spode/gpu/part_renderer.hpp"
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

// What view-part shows: the part, where it is seen from, and its name.
struct Scene {
  spode::assets::LoadedPart part;
  spode::gpu::PartView view;
  std::string title;
};

constexpr float kRadiansPerDegree = 3.14159265f / 180.0f;
constexpr float kRadiansPerPixelDragged = 0.01f;

// Draws the window's next image and presents it: the part if there is a
// renderer, or else a plain color. Returns false if there was no image to draw
// to this time, after setting the surface up again.
bool draw_frame(const spode::gpu::Gpu& gpu, SDL_Window* window, wgpu::TextureFormat format,
                spode::gpu::PartRenderer* renderer, const spode::gpu::PartView& view) {
  wgpu::SurfaceTexture target;
  gpu.surface.GetCurrentTexture(&target);
  if (target.status != wgpu::SurfaceGetCurrentTextureStatus::SuccessOptimal &&
      target.status != wgpu::SurfaceGetCurrentTextureStatus::SuccessSuboptimal) {
    configure(gpu, window, format);
    return false;
  }

  if (renderer != nullptr) {
    renderer->draw(target.texture.CreateView(), target.texture.GetWidth(), target.texture.GetHeight(), view);
  } else {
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
  }
  if (gpu.surface.Present() != wgpu::Status::Success) throw std::runtime_error("could not present a frame");
  return true;
}

// Opens the window and presents frames until it is closed or `frame_limit`
// frames are out (never, if it is negative). Shows `scene` if there is one.
void run(bool software, long frame_limit, Scene* scene) {
  // Surfaces are only made for X11 windows so far, so ask SDL for X11 even where
  // it would pick Wayland. The SDL_VIDEO_DRIVER environment variable still wins.
  SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "x11");
  if (!SDL_Init(SDL_INIT_VIDEO)) fail_sdl("could not start SDL");
  SDL_Window* window = SDL_CreateWindow(scene != nullptr ? scene->title.c_str() : "Spode", 1280, 720, SDL_WINDOW_RESIZABLE);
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
    // A format that takes colors as they are is preferred over one that
    // converts them from linear light, so that a window shows the same
    // picture as --image writes.
    wgpu::TextureFormat format = capabilities.formats[0];
    for (std::size_t i = 0; i < capabilities.formatCount; ++i) {
      if (capabilities.formats[i] == wgpu::TextureFormat::BGRA8Unorm || capabilities.formats[i] == wgpu::TextureFormat::RGBA8Unorm) {
        format = capabilities.formats[i];
        break;
      }
    }
    configure(gpu, window, format);
    std::optional<spode::gpu::PartRenderer> renderer;
    if (scene != nullptr) {
      renderer.emplace(gpu, scene->part.mesh, scene->part.texture ? &*scene->part.texture : nullptr, format);
    }
    spode::gpu::PartView view = scene != nullptr ? scene->view : spode::gpu::PartView{};

    long frames = 0;
    for (bool running = true; running && (frame_limit < 0 || frames < frame_limit);) {
      SDL_Event event;
      while (SDL_PollEvent(&event)) {
        if (event.type == SDL_EVENT_QUIT) running = false;
        if (event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) configure(gpu, window, format);
        if (event.type == SDL_EVENT_MOUSE_MOTION && (event.motion.state & SDL_BUTTON_LMASK) != 0) {
          // Dragging right turns the part to the right; dragging down looks at it from higher up.
          view.yaw -= event.motion.xrel * kRadiansPerPixelDragged;
          view.pitch = std::clamp(view.pitch + event.motion.yrel * kRadiansPerPixelDragged, -1.55f, 1.55f);
        }
      }
      // A window with no pixels, such as a minimized one, has nothing to draw to.
      int width = 0, height = 0;
      SDL_GetWindowSizeInPixels(window, &width, &height);
      if (width <= 0 || height <= 0) {
        SDL_Delay(50);
        continue;
      }
      if (draw_frame(gpu, window, format, renderer ? &*renderer : nullptr, view)) ++frames;
    }
    std::cout << "frames presented: " << frames << '\n';
    gpu.surface.Unconfigure();
  }
  SDL_DestroyWindow(window);
  SDL_Quit();
}

// Finds and reads the part, and says what was found.
Scene load_scene(const std::string& install, const std::string& name) {
  const spode::assets::Packages packages{std::filesystem::path(install)};
  const spode::assets::Part part = spode::assets::find_part(packages, name);
  Scene scene;
  scene.part = spode::assets::load_part(packages, part);
  scene.title = "Spode: " + name;
  std::cout << "part: " << name << ", described in " << part.package.filename().string() << '\n'
            << "mesh: " << scene.part.mesh.vertices.size() << " vertices, " << scene.part.mesh.indices.size() / 3 << " triangles\n";
  if (scene.part.texture) {
    std::cout << "texture: " << scene.part.texture->width << " by " << scene.part.texture->height << " pixels\n";
  } else {
    std::cout << "texture: none (the part names no diffuse texture)\n";
  }
  return scene;
}

// Draws the scene once, off screen on a software adapter, into a PNG file.
void write_image(const Scene& scene, const std::string& path) {
  spode::gpu::GpuOptions options;
  options.software = true;
  const spode::gpu::Gpu gpu = spode::gpu::create_gpu(options);
  std::cout << "adapter: " << spode::gpu::describe_adapter(gpu.adapter) << '\n';
  spode::formats::PngImage image;
  image.width = 1024;
  image.height = 768;
  image.rgba = spode::gpu::render_part(gpu, scene.part.mesh, scene.part.texture ? &*scene.part.texture : nullptr, image.width,
                                       image.height, scene.view);
  const std::vector<std::uint8_t> file = spode::formats::write_png(image);
  std::ofstream out(path, std::ios::binary);
  out.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
  out.close();
  if (!out) throw std::runtime_error("cannot write " + path);
  std::cout << "wrote " << path << '\n';
}

// A whole number that is not negative, or -2 if `text` is not one.
long parse_count(const char* text) {
  char* end = nullptr;
  const long value = std::strtol(text, &end, 10);
  return end == text || *end != '\0' || value < 0 ? -2 : value;
}

// A number of degrees as radians, or nothing if `text` is not a number.
std::optional<float> parse_degrees(const char* text) {
  char* end = nullptr;
  const float value = std::strtof(text, &end);
  if (end == text || *end != '\0' || !(value >= -100000.0f && value <= 100000.0f)) return std::nullopt;
  return value * kRadiansPerDegree;
}

int usage() {
  std::cerr << "usage: spode [--version] [--software] [--frames <n>]\n"
               "       spode view-part <install> <name> [--software] [--frames <n>]\n"
               "                       [--yaw <degrees>] [--pitch <degrees>] [--image <file.png>]\n";
  return 2;
}

}  // namespace

int main(int argc, char** argv) {
  const bool view_part = argc > 1 && std::string_view(argv[1]) == "view-part";
  if (view_part && argc < 4) return usage();
  bool software = false;
  long frame_limit = -1;
  spode::gpu::PartView view{300 * kRadiansPerDegree, 15 * kRadiansPerDegree};
  std::string image;
  for (int i = view_part ? 4 : 1; i < argc; ++i) {
    const std::string_view argument = argv[i];
    const bool has_value = i + 1 < argc;
    if (argument == "--version" && !view_part) {
      std::cout << "Spode " << spode::version() << '\n';
      return 0;
    } else if (argument == "--software") {
      software = true;
    } else if (argument == "--frames" && has_value) {
      frame_limit = parse_count(argv[++i]);
      if (frame_limit == -2) return usage();
    } else if (view_part && (argument == "--yaw" || argument == "--pitch") && has_value) {
      const std::optional<float> angle = parse_degrees(argv[++i]);
      if (!angle) return usage();
      (argument == "--yaw" ? view.yaw : view.pitch) = *angle;
    } else if (view_part && argument == "--image" && has_value) {
      image = argv[++i];
    } else {
      return usage();
    }
  }
  try {
    if (!view_part) {
      run(software, frame_limit, nullptr);
      return 0;
    }
    Scene scene = load_scene(argv[2], argv[3]);
    scene.view = view;
    if (!image.empty()) {
      write_image(scene, image);
    } else {
      run(software, frame_limit, &scene);
    }
  } catch (const std::exception& error) {
    std::cerr << "error: " << error.what() << '\n';
    return 1;
  }
  return 0;
}
