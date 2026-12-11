#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#include "spode/shaders/d3d9_bytecode.hpp"

namespace spode::shaders {

// Translates a Direct3D 9 shader, as read_d3d9_shader() returns it, to a WGSL
// module with one entry point, `main`. The WGSL keeps the register names of
// the shader assembly language, one statement per instruction.
//
// How the module meets the rest of a WebGPU pipeline:
// - The float constants c0, c1, ... that the program sets are one uniform,
//   `constants`, an array of vec4f: 256 at @group(0) @binding(0) for a vertex
//   shader and 224 at @group(0) @binding(1) for a pixel shader. A constant the
//   shader defines itself is a value in `main` and never read from the
//   uniform, except by an instruction that picks the constant at run time
//   (c[a0.x + n]). Direct3D lets the shader's own value win there too, so the
//   caller has to put the values a shader defines into the uniform as well.
// - Sampler sN of a pixel shader is a texture `tN` at @group(1) @binding(2N)
//   and a sampler `sN` at @group(1) @binding(2N + 1).
// - Input vN of a vertex shader is at @location(N), as a vec4f.
// - What a vertex shader hands to a pixel shader is matched by usage, as
//   Direct3D does: texture coordinate n is at @location(n) and color n at
//   @location(8 + n), each a vec4f. The position is @builtin(position).
// - A pixel shader returns the color oC0 at @location(0).
//
// Where this differs from Direct3D 9, or rests on its documentation alone:
// - A component of an output that the shader never writes is 0, where
//   Direct3D leaves it undefined. The exception is a texture coordinate of a
//   vertex shader before model 3, which starts as (0, 0, 0, 1) as in Direct3D.
// - mova rounds a value half way between two integers to the even one, and
//   c[a0.x + n] past either end of the constants reads some constant, which
//   one being up to the WebGPU implementation. Direct3D says "round to
//   nearest" and leaves the second undefined.
// - Every vertex input is a vec4f. WebGPU does not hand an integer vertex
//   format (Direct3D's UBYTE4, SHORT2, SHORT4) to a float input, so the
//   caller has to convert such data.
// - The colors a vertex shader before model 3 writes are clamped to 0..1,
//   as Direct3D's documentation says of them.
// - rcp of 0, rsq of 0, log of 0 and nrm of a zero vector give what WGSL
//   gives for them, not what Direct3D gives (its largest float for the first
//   two and the last).
// - texkill discards the pixel if any of the four components is negative.
//   Direct3D's reference describes the first three; four is what a compiled
//   clip() relies on from model 2 on. Not checked against the game.
// - WebGPU refuses a pipeline whose pixel shader reads a value the vertex
//   shader does not pass on. Direct3D 9 draws with it.
// - Direct3D 9 puts pixel centers on whole numbers and WebGPU half way
//   between: the translation does not shift positions by that half pixel.
// - Partial precision and centroid sampling are ignored.
struct Translation {
  std::string wgsl;
  // One vertex shader input, or one value passed between the stages.
  struct Attribute {
    std::uint32_t location = 0;
    Usage usage = Usage::kPosition;
    std::uint8_t usage_index = 0;
    bool operator==(const Attribute&) const = default;
  };
  // A vertex shader's inputs, by location.
  std::vector<Attribute> vertex_inputs;
  // A vertex shader's outputs other than the position, or a pixel shader's inputs, by location.
  std::vector<Attribute> links;
  struct Texture {
    std::uint16_t number = 0;  // N of sN
    SamplerType type = SamplerType::kNone;
    bool operator==(const Texture&) const = default;
  };
  // The samplers a pixel shader declares, by number.
  std::vector<Texture> textures;
};

inline constexpr unsigned kVertexConstantCount = 256;
inline constexpr unsigned kPixelConstantCount = 224;

// Thrown for a shader that uses something the translator does not handle.
class TranslateError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// The translator handles what the original game's shaders use, and throws
// TranslateError, naming the cause, for anything else: among them subroutines,
// break, predicates, bool and non-literal integer constants, the texture
// instructions other than texld and projected texld, volume textures, textures
// in a vertex shader, several render targets, a depth output, fog and point
// size outputs, vPos and vFace, and a register declared with two usages.
Translation translate_to_wgsl(const Shader& shader);

}  // namespace spode::shaders
