#include "spode/shaders/d3d9_to_wgsl.hpp"

#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

#include "../formats/check.hpp"
#include "assemble.hpp"

using namespace spode::shaders;
using namespace assemble;
using Bytes = std::vector<std::uint8_t>;
using R = RegisterType;

namespace {

Translation translate(const Bytes& bytes) { return translate_to_wgsl(read_d3d9_shader(bytes)); }

// Compares whole modules, and prints the translation when it differs.
void check_text(const Translation& translation, const std::string& expected) {
  CHECK(translation.wgsl == expected);
  if (translation.wgsl != expected) std::cerr << "---- got ----\n" << translation.wgsl << "---- expected ----\n" << expected;
}

const std::uint32_t kX = swizzle(0, 0, 0, 0);
const std::uint32_t kW = swizzle(3, 3, 3, 3);

// A model 3 vertex shader with a loop over constants, an address register and a branch.
void test_vertex_shader() {
  const Translation t = translate(shader(vs(3, 0), {
      dcl(dst(R::kInput, 0), 0),            // dcl_position v0
      dcl(dst(R::kInput, 3), 5, 1),         // dcl_texcoord1 v3
      dcl(dst(R::kOutput, 0), 0),           // dcl_position o0
      dcl(dst(R::kOutput, 1, 0x3), 5, 2),   // dcl_texcoord2 o1.xy
      dcl(dst(R::kOutput, 2), 10, 1),       // dcl_color1 o2
      def(4, 1.0f, -0.5f, 0.1f, 3.402823466e+38f),  // the last is the largest float
      op(Opcode::kDefI, {dst(R::kConstInt, 0), 3, 2, 4, 0}),
      op(Opcode::kDp4, {dst(R::kOutput, 0, 0x1), src(R::kInput, 0), src(R::kConst, 8)}),
      op(Opcode::kMovA, {dst(R::kAddressOrTexture, 0, 0x1), src(R::kInput, 3, kW)}),
      op(Opcode::kMov, {dst(R::kTemp, 0), src(R::kConst, 20) | kRelative, src(R::kAddressOrTexture, 0, kX)}),
      op(Opcode::kLoop, {src(R::kLoop, 0), src(R::kConstInt, 0)}),
      op(Opcode::kMad, {dst(R::kTemp, 0, 0x7), src(R::kTemp, 0), src(R::kConst, 4, kXyzw, 1),
                        src(R::kConst, 30) | kRelative, src(R::kLoop, 0)}),
      op(Opcode::kEndLoop),
      op(Opcode::kIfC, {src(R::kTemp, 0, kX), src(R::kConst, 4, kW, 11)}, 4),
      op(Opcode::kSge, {dst(R::kOutput, 2), src(R::kTemp, 0), src(R::kConst, 4, kXyzw, 12)}),
      op(Opcode::kElse),
      op(Opcode::kNrm, {dst(R::kOutput, 2, 0x7), src(R::kTemp, 0)}),
      op(Opcode::kEndIf),
      op(Opcode::kMov, {dst(R::kOutput, 1, 0x3), src(R::kInput, 3, swizzle(1, 0, 0, 0))}),
  }));
  check_text(t, R"(@group(0) @binding(0) var<uniform> constants: array<vec4f, 256>;

struct Input {
  @location(0) v0: vec4f,
  @location(3) v3: vec4f,
}
struct Output {
  @builtin(position) o0: vec4f,
  @location(2) o1: vec4f,
  @location(9) o2: vec4f,
}

@vertex fn main(input: Input) -> Output {
  var o0: vec4f;
  var o1: vec4f;
  var o2: vec4f;
  var r0: vec4f;
  var a0: vec4i;
  let c4 = vec4f(1.0, -0.5, 0.100000001, 3.4028234663852886e+38);
  o0 = select(o0, vec4f(dot(input.v0, constants[8])), vec4<bool>(true, false, false, false));
  a0 = select(a0, vec4i(round(input.v3.wwww)), vec4<bool>(true, false, false, false));
  r0 = constants[a0.x + 20];
  var aL1 = 2;
  for (var i1 = 0; i1 < 3; i1 += 1) {
    r0 = select(r0, r0 * (-c4) + constants[aL1 + 30], vec4<bool>(true, true, true, false));
    aL1 += 4;
  }
  if (r0.xxxx.x < abs(c4.wwww).x) {
    o2 = vec4f(r0 >= (-abs(c4)));
  } else {
    o2 = select(o2, r0 * inverseSqrt(dot(r0.xyz, r0.xyz)), vec4<bool>(true, true, true, false));
  }
  o1 = select(o1, input.v3.yxxx, vec4<bool>(true, true, false, false));
  return Output(o0, o1, o2);
}
)");
  CHECK(t.vertex_inputs == (std::vector<Translation::Attribute>{{0, Usage::kPosition, 0}, {3, Usage::kTexCoord, 1}}));
  CHECK(t.links == (std::vector<Translation::Attribute>{{2, Usage::kTexCoord, 2}, {9, Usage::kColor, 1}}));
  CHECK(t.textures.empty());
}

// A model 2 pixel shader that samples a 2D and a cube texture and may discard the pixel.
void test_pixel_shader() {
  const Translation t = translate(shader(ps(2, 0), {
      dcl(dst(R::kAddressOrTexture, 1), 0),   // dcl t1
      dcl(dst(R::kInput, 0), 0),              // dcl v0
      dcl(dst(R::kSampler, 0), 0, 0, 2),      // dcl_2d s0
      dcl(dst(R::kSampler, 5), 0, 0, 3),      // dcl_cube s5
      op(Opcode::kTexLd, {dst(R::kTemp, 0), src(R::kAddressOrTexture, 1), src(R::kSampler, 0)}),
      op(Opcode::kTexLd, {dst(R::kTemp, 1), src(R::kAddressOrTexture, 1), src(R::kSampler, 5)}, 1),
      op(Opcode::kTexKill, {dst(R::kTemp, 1)}),
      op(Opcode::kLrp, {dst(R::kTemp, 0, 0xF, 1), src(R::kInput, 0, kW), src(R::kTemp, 0), src(R::kTemp, 1)}),
      op(Opcode::kCmp, {dst(R::kTemp, 0, 0x8), src(R::kConst, 2), src(R::kTemp, 0), src(R::kTemp, 1)}),
      op(Opcode::kMov, {dst(R::kColorOut, 0), src(R::kTemp, 0)}),
  }));
  check_text(t, R"(diagnostic(off, derivative_uniformity);

@group(0) @binding(1) var<uniform> constants: array<vec4f, 224>;
@group(1) @binding(0) var t0: texture_2d<f32>;
@group(1) @binding(1) var s0: sampler;
@group(1) @binding(10) var t5: texture_cube<f32>;
@group(1) @binding(11) var s5: sampler;

struct Input {
  @location(1) t1: vec4f,
  @location(8) v0: vec4f,
}

@fragment fn main(input: Input) -> @location(0) vec4f {
  var oC0: vec4f;
  var r0: vec4f;
  var r1: vec4f;
  r0 = textureSample(t0, s0, input.t1.xy);
  r1 = textureSample(t5, s5, (input.t1.xyz / input.t1.w));
  if (any(r1 < vec4f(0.0))) { discard; }
  r0 = saturate(input.v0.wwww * (r0 - r1) + r1);
  r0 = select(r0, select(r1, r0, constants[2] >= vec4f(0.0)), vec4<bool>(false, false, false, true));
  oC0 = r0;
  return oC0;
}
)");
  CHECK(t.vertex_inputs.empty());
  CHECK(t.links == (std::vector<Translation::Attribute>{{1, Usage::kTexCoord, 1}, {8, Usage::kColor, 0}}));
  CHECK(t.textures == (std::vector<Translation::Texture>{{0, SamplerType::k2d}, {5, SamplerType::kCube}}));
}

// A vertex shader before model 3 names its outputs by register, and its colors are clamped.
void test_model_2_vertex_shader() {
  const Translation t = translate(shader(vs(2, 0), {
      dcl(dst(R::kInput, 0), 0),
      op(Opcode::kMov, {dst(R::kRasterOut, 0), src(R::kInput, 0)}),
      op(Opcode::kMov, {dst(R::kAttributeOut, 1), src(R::kConst, 0)}),
      op(Opcode::kMov, {dst(R::kOutput, 3, 0x3), src(R::kConst, 1)}),
  }));
  check_text(t, R"(@group(0) @binding(0) var<uniform> constants: array<vec4f, 256>;

struct Input {
  @location(0) v0: vec4f,
}
struct Output {
  @builtin(position) oPos: vec4f,
  @location(3) oT3: vec4f,
  @location(9) oD1: vec4f,
}

@vertex fn main(input: Input) -> Output {
  var oPos: vec4f;
  var oT3 = vec4f(0.0, 0.0, 0.0, 1.0);
  var oD1: vec4f;
  oPos = input.v0;
  oD1 = constants[0];
  oT3 = select(oT3, constants[1], vec4<bool>(true, true, false, false));
  return Output(oPos, oT3, saturate(oD1));
}
)");
}

bool rejects(std::uint32_t version, std::initializer_list<Tokens> instructions) {
  try {
    translate(shader(version, instructions));
  } catch (const TranslateError&) {
    return true;
  }
  return false;
}

void test_rejects() {
  const Tokens position = dcl(dst(R::kOutput, 0), 0);
  const Tokens write = op(Opcode::kMov, {dst(R::kOutput, 0), src(R::kConst, 0)});
  const Tokens color = op(Opcode::kMov, {dst(R::kColorOut, 0), src(R::kConst, 0)});
  CHECK(!rejects(vs(3, 0), {position, write}));
  CHECK(!rejects(ps(3, 0), {color}));

  CHECK(rejects(vs(3, 0), {write}));                                                        // no position declared
  CHECK(rejects(vs(3, 0), {position, op(Opcode::kMov, {dst(R::kOutput, 0), src(R::kInput, 0)})}));    // v0 not declared
  CHECK(rejects(vs(3, 0), {position, dcl(dst(R::kOutput, 1), 0), write}));                   // two positions
  CHECK(rejects(vs(3, 0), {position, dcl(dst(R::kOutput, 1), 3), write}));                   // a normal passed on
  CHECK(rejects(vs(3, 0), {position, dcl(dst(R::kOutput, 1), 5, 8), write}));                // texture coordinate 8
  CHECK(rejects(vs(3, 0), {position, dcl(dst(R::kSampler, 0), 0, 0, 2), write}));            // a texture in a vertex shader
  CHECK(rejects(vs(3, 0), {position, op(Opcode::kMov, {dst(R::kOutput, 0), src(R::kConst, 256)})}));
  CHECK(rejects(ps(3, 0), {op(Opcode::kMov, {dst(R::kColorOut, 0), src(R::kConst, 224)})}));
  CHECK(rejects(vs(2, 0), {op(Opcode::kMov, {dst(R::kRasterOut, 1), src(R::kConst, 0)})}));   // fog
  CHECK(rejects(ps(3, 0), {op(Opcode::kMov, {dst(R::kColorOut, 1), src(R::kConst, 0)})}));    // a second render target
  CHECK(rejects(ps(3, 0), {op(Opcode::kMov, {dst(R::kDepthOut, 0), src(R::kConst, 0)})}));
  CHECK(rejects(ps(3, 0), {dcl(dst(R::kSampler, 0), 0, 0, 4), color}));                      // a volume texture
  CHECK(rejects(ps(3, 0), {op(Opcode::kTexLd, {dst(R::kTemp, 0), src(R::kConst, 0), src(R::kSampler, 0)}), color}));
  // Flow control that does not pair up, and a loop whose count the shader does not define.
  CHECK(rejects(ps(3, 0), {color, op(Opcode::kEndIf)}));
  CHECK(rejects(ps(3, 0), {color, op(Opcode::kElse)}));
  CHECK(rejects(ps(3, 0), {color, op(Opcode::kIfC, {src(R::kConst, 0), src(R::kConst, 1)}, 1)}));
  CHECK(rejects(ps(3, 0), {color, op(Opcode::kIfC, {src(R::kConst, 0), src(R::kConst, 1)}, 7), op(Opcode::kEndIf)}));
  CHECK(rejects(ps(3, 0), {color, op(Opcode::kRep, {src(R::kConstInt, 0)}), op(Opcode::kEndRep)}));
  CHECK(rejects(vs(3, 0), {position, write, op(Opcode::kMov, {dst(R::kTemp, 0), src(R::kConst, 0) | kRelative, src(R::kLoop, 0)})}));
  // Instructions the translator has no rule for, and one with a parameter missing.
  CHECK(rejects(ps(3, 0), {color, op(Opcode::kDsX, {dst(R::kTemp, 0), src(R::kConst, 0)})}));
  CHECK(rejects(ps(3, 0), {color, op(Opcode::kBreak)}));
  CHECK(rejects(ps(3, 0), {color, op(Opcode::kAdd, {dst(R::kTemp, 0), src(R::kConst, 0)})}));
  CHECK(rejects(ps(3, 0), {color, op(Opcode::kDefB, {dst(R::kConstBool, 0), 1})}));
  // A register with two usages, as model 3 allows: dcl_texcoord0 o1.xy with dcl_texcoord1 o1.zw.
  CHECK(rejects(vs(3, 0), {position, dcl(dst(R::kOutput, 1, 0x3), 5, 0), dcl(dst(R::kOutput, 1, 0xC), 5, 1), write}));
  const Tokens write_o1 = op(Opcode::kMov, {dst(R::kOutput, 1), src(R::kConst, 0)});
  CHECK(!rejects(vs(3, 0), {dcl(dst(R::kOutput, 1), 0), write_o1}));
  CHECK(rejects(vs(3, 0), {dcl(dst(R::kOutput, 1), 5, 0), dcl(dst(R::kOutput, 1), 0), write_o1}));
  CHECK(rejects(ps(3, 0), {dcl(dst(R::kInput, 0, 0x3), 5, 0), dcl(dst(R::kInput, 0, 0xC), 5, 1), color}));
  // A second else, a write to a0 that is not a plain mova, and a color written by a vertex shader.
  const Tokens if_greater = op(Opcode::kIfC, {src(R::kConst, 0), src(R::kConst, 1)}, 1);
  CHECK(!rejects(ps(3, 0), {color, if_greater, op(Opcode::kElse), op(Opcode::kEndIf)}));
  CHECK(rejects(ps(3, 0), {color, if_greater, op(Opcode::kElse), op(Opcode::kElse), op(Opcode::kEndIf)}));
  const std::uint32_t a0 = dst(R::kAddressOrTexture, 0);
  CHECK(!rejects(vs(3, 0), {position, write, op(Opcode::kMovA, {a0, src(R::kConst, 0)})}));
  CHECK(rejects(vs(3, 0), {position, write, op(Opcode::kMov, {a0, src(R::kConst, 0)})}));
  CHECK(rejects(vs(3, 0), {position, write, op(Opcode::kAdd, {a0, src(R::kConst, 0), src(R::kConst, 1)})}));
  CHECK(rejects(vs(3, 0), {position, write, op(Opcode::kMovA, {a0 | (1u << 20), src(R::kConst, 0)})}));
  CHECK(rejects(vs(3, 0), {position, write, color}));
}

}  // namespace

int main() {
  test_vertex_shader();
  test_pixel_shader();
  test_model_2_vertex_shader();
  test_rejects();
  return check_result();
}
