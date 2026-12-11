// pipeline_errors() accepts two modules that fit together and says why others do not.
#include <cstdint>
#include <exception>
#include <iostream>
#include <string>
#include <vector>

#include "../formats/check.hpp"
#include "spode/gpu/gpu.hpp"

int main() {
  try {
    spode::gpu::GpuOptions options;
    options.software = true;
    const spode::gpu::Gpu gpu = spode::gpu::create_gpu(options);
    const std::string vertex =
        "struct Out { @builtin(position) p: vec4f, @location(2) uv: vec4f }\n"
        "@vertex fn main(@location(0) at: vec4f, @location(5) uv: vec4f) -> Out { return Out(at, uv); }\n";
    const std::string fragment = "@fragment fn main(@location(2) uv: vec4f) -> @location(0) vec4f { return uv; }\n";
    const std::vector<std::uint32_t> locations{0, 5};
    CHECK(spode::gpu::pipeline_errors(gpu, vertex, fragment, locations).empty());

    // A module that is not WGSL: the compiler's message comes back.
    const std::string broken = spode::gpu::pipeline_errors(gpu, vertex, "@fragment fn main() -> { nonsense }", locations);
    std::cout << "broken module: " << broken.substr(0, broken.find('\n')) << '\n';
    CHECK(!broken.empty());
    // The pixel shader reads a location the vertex shader does not write.
    const std::string other = "@fragment fn main(@location(3) uv: vec4f) -> @location(0) vec4f { return uv; }\n";
    CHECK(!spode::gpu::pipeline_errors(gpu, vertex, other, locations).empty());
    // The vertex shader reads an attribute that no buffer supplies.
    CHECK(!spode::gpu::pipeline_errors(gpu, vertex, fragment, std::vector<std::uint32_t>{0}).empty());
    // An error in one call does not stay behind for the next.
    CHECK(spode::gpu::pipeline_errors(gpu, vertex, fragment, locations).empty());
  } catch (const std::exception& error) {
    std::cerr << "error: " << error.what() << '\n';
    return 1;
  }
  return check_result();
}
