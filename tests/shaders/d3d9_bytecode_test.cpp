#include "spode/shaders/d3d9_bytecode.hpp"

#include <cstdint>
#include <vector>

#include "../formats/check.hpp"
#include "assemble.hpp"
#include "spode/formats/format_error.hpp"

using namespace spode::shaders;
using namespace assemble;
using spode::formats::FormatError;
using Bytes = std::vector<std::uint8_t>;
using R = RegisterType;

namespace {

void test_vertex_shader() {
  const Bytes bytes = shader(vs(3, 0), {
      {0x0002FFFE, 0x11111111, 0x22222222},  // a comment of two tokens, which the reader skips
      dcl(dst(R::kInput, 2), 3),                       // dcl_normal v2
      dcl(dst(R::kOutput, 1, 0x3), 5, 4),              // dcl_texcoord4 o1.xy
      def(7, 1.5f, -2.0f, 0.0f, 0.25f),
      op(Opcode::kDefI, {dst(R::kConstInt, 3), 4, 0xFFFFFFFF, 1, 0}),
      op(Opcode::kDefB, {dst(R::kConstBool, 5), 1}),
      // mad_sat r1.xz, -v2.wzyx, c[a0.y + 20], |r0|
      op(Opcode::kMad, {dst(R::kTemp, 1, 0x5, 1), src(R::kInput, 2, swizzle(3, 2, 1, 0), 1),
                        src(R::kConst, 20) | kRelative, src(R::kAddressOrTexture, 0, swizzle(1, 2, 3, 0)),
                        src(R::kTemp, 0, kXyzw, 11)}),
      op(Opcode::kIfC, {src(R::kTemp, 1, swizzle(0, 0, 0, 0)), src(R::kConst, 7, swizzle(3, 3, 3, 3), 12)}, 3),
      op(Opcode::kEndIf),
  });
  const Shader s = read_d3d9_shader(bytes);
  CHECK(s.stage == Stage::kVertex);
  CHECK(s.major == 3 && s.minor == 0);

  CHECK(s.declarations.size() == 2);
  CHECK(s.declarations[0].reg.reg == (Register{R::kInput, 2}));
  CHECK(s.declarations[0].reg.write_mask == 0xF);
  CHECK(s.declarations[0].usage == Usage::kNormal && s.declarations[0].usage_index == 0);
  CHECK(s.declarations[0].sampler_type == SamplerType::kNone);
  CHECK(s.declarations[1].reg.reg == (Register{R::kOutput, 1}));
  CHECK(s.declarations[1].reg.write_mask == 0x3);
  CHECK(s.declarations[1].usage == Usage::kTexCoord && s.declarations[1].usage_index == 4);

  CHECK(s.float_constants == (std::vector<FloatConstant>{{7, {1.5f, -2.0f, 0.0f, 0.25f}}}));
  CHECK(s.int_constants == (std::vector<IntConstant>{{3, {4, -1, 1, 0}}}));
  CHECK(s.bool_constants == (std::vector<BoolConstant>{{5, true}}));

  CHECK(s.instructions.size() == 3);
  const Instruction& mad = s.instructions[0];
  CHECK(mad.opcode == Opcode::kMad && mad.control == 0);
  CHECK(mad.destination == (Destination{{R::kTemp, 1}, 0x5, true, false, false}));
  CHECK(mad.sources.size() == 3);
  CHECK(mad.sources[0] == (Source{{R::kInput, 2}, {3, 2, 1, 0}, SourceModifier::kNegate, {}}));
  CHECK(mad.sources[1] == (Source{{R::kConst, 20}, {0, 1, 2, 3}, SourceModifier::kNone,
                                  Source::Relative{{R::kAddressOrTexture, 0}, 1}}));
  CHECK(mad.sources[2] == (Source{{R::kTemp, 0}, {0, 1, 2, 3}, SourceModifier::kAbs, {}}));
  const Instruction& ifc = s.instructions[1];
  CHECK(ifc.opcode == Opcode::kIfC && ifc.control == 3);
  CHECK(!ifc.destination);
  CHECK(ifc.sources.size() == 2);
  CHECK(ifc.sources[1] == (Source{{R::kConst, 7}, {3, 3, 3, 3}, SourceModifier::kAbsNegate, {}}));
  CHECK(s.instructions[2] == (Instruction{Opcode::kEndIf, 0, {}, {}}));
}

void test_pixel_shader() {
  const Bytes bytes = shader(ps(2, 1), {
      dcl(dst(R::kAddressOrTexture, 0, 0x3), 0),   // dcl t0.xy
      dcl(dst(R::kSampler, 4), 0, 0, 3),           // dcl_cube s4
      dcl(dst(R::kInput, 1, 0xF, 4), 0),           // dcl_centroid v1
      op(Opcode::kTexLd, {dst(R::kTemp, 0, 0xF, 2), src(R::kAddressOrTexture, 0), src(R::kSampler, 4)}, 1),
      op(Opcode::kTexKill, {dst(R::kTemp, 0)}),
      op(Opcode::kMov, {dst(R::kColorOut, 0), src(R::kTemp, 0)}),
  });
  const Shader s = read_d3d9_shader(bytes);
  CHECK(s.stage == Stage::kPixel);
  CHECK(s.major == 2 && s.minor == 1);
  CHECK(s.declarations.size() == 3);
  CHECK(s.declarations[0].reg.reg == (Register{R::kAddressOrTexture, 0}));
  CHECK(s.declarations[1].reg.reg == (Register{R::kSampler, 4}));
  CHECK(s.declarations[1].sampler_type == SamplerType::kCube);
  CHECK(s.declarations[2].reg == (Destination{{R::kInput, 1}, 0xF, false, false, true}));
  CHECK(s.instructions.size() == 3);
  CHECK(s.instructions[0].opcode == Opcode::kTexLd && s.instructions[0].control == 1);
  CHECK(s.instructions[0].destination == (Destination{{R::kTemp, 0}, 0xF, false, true, false}));
  CHECK(s.instructions[0].sources.size() == 2);
  CHECK(s.instructions[1].opcode == Opcode::kTexKill);
  CHECK(s.instructions[1].destination == (Destination{{R::kTemp, 0}, 0xF, false, false, false}));
  CHECK(s.instructions[1].sources.empty());
  CHECK(s.instructions[2].destination->reg == (Register{R::kColorOut, 0}));
}

void test_rejects() {
  const Tokens mov = op(Opcode::kMov, {dst(R::kTemp, 0), src(R::kConst, 0)});
  CHECK(read_d3d9_shader(shader(vs(2, 0), {mov})).instructions.size() == 1);

  CHECK_THROWS(read_d3d9_shader(Bytes{}), FormatError);
  Bytes odd = shader(vs(2, 0), {mov});
  odd.push_back(0);
  CHECK_THROWS(read_d3d9_shader(odd), FormatError);
  CHECK_THROWS(read_d3d9_shader(shader(0x12340300, {mov})), FormatError);  // not a shader version
  CHECK_THROWS(read_d3d9_shader(shader(vs(1, 1), {mov})), FormatError);
  CHECK_THROWS(read_d3d9_shader(shader(ps(4, 0), {mov})), FormatError);

  // No end token, and an instruction cut short.
  Bytes cut = shader(vs(2, 0), {mov});
  cut.resize(cut.size() - 4);
  CHECK_THROWS(read_d3d9_shader(cut), FormatError);
  cut.resize(cut.size() - 4);
  CHECK_THROWS(read_d3d9_shader(cut), FormatError);
  // A comment longer than the rest of the shader.
  CHECK_THROWS(read_d3d9_shader(shader(vs(2, 0), {{0x0005FFFE, 1, 2}})), FormatError);
  // Tokens after the end token.
  Bytes extra = shader(vs(2, 0), {mov});
  extra.insert(extra.end(), {0, 0, 0, 0});
  CHECK_THROWS(read_d3d9_shader(extra), FormatError);

  CHECK_THROWS(read_d3d9_shader(shader(vs(2, 0), {op(static_cast<Opcode>(67), {dst(R::kTemp, 0)})})), FormatError);
  // A predicated instruction.
  Tokens predicated = mov;
  predicated[0] |= 1u << 28;
  CHECK_THROWS(read_d3d9_shader(shader(vs(2, 0), {predicated})), FormatError);
  // A destination with relative addressing, with a result shift, and with an unknown modifier.
  CHECK_THROWS(read_d3d9_shader(shader(vs(3, 0), {op(Opcode::kMov, {dst(R::kOutput, 0) | kRelative, src(R::kConst, 0)})})),
               FormatError);
  CHECK_THROWS(read_d3d9_shader(shader(ps(2, 0), {op(Opcode::kMov, {dst(R::kTemp, 0) | (1u << 24), src(R::kConst, 0)})})),
               FormatError);
  CHECK_THROWS(read_d3d9_shader(shader(ps(2, 0), {op(Opcode::kMov, {dst(R::kTemp, 0, 0xF, 8), src(R::kConst, 0)})})),
               FormatError);
  // A source modifier of shader model 1, and a register type past the last.
  CHECK_THROWS(read_d3d9_shader(shader(ps(2, 0), {op(Opcode::kMov, {dst(R::kTemp, 0), src(R::kConst, 0, kXyzw, 2)})})),
               FormatError);
  CHECK_THROWS(read_d3d9_shader(shader(ps(2, 0), {op(Opcode::kMov, {dst(R::kTemp, 0), src(static_cast<R>(20), 0)})})),
               FormatError);
  // A relative source whose second token is outside the instruction.
  Tokens short_relative = op(Opcode::kMov, {dst(R::kTemp, 0), src(R::kConst, 0) | kRelative});
  CHECK_THROWS(read_d3d9_shader(shader(vs(2, 0), {short_relative, mov})), FormatError);
  // Definitions and declarations of the wrong length, an unknown sampler type and an unknown usage.
  CHECK_THROWS(read_d3d9_shader(shader(vs(2, 0), {op(Opcode::kDef, {dst(R::kConst, 0), 0, 0, 0})})), FormatError);
  // Definitions of registers that are not constants of their kind.
  CHECK_THROWS(read_d3d9_shader(shader(vs(2, 0), {op(Opcode::kDef, {dst(R::kTemp, 1), 0, 0, 0, 0})})), FormatError);
  CHECK_THROWS(read_d3d9_shader(shader(vs(2, 0), {op(Opcode::kDef, {dst(R::kConst2, 0), 0, 0, 0, 0})})), FormatError);
  CHECK_THROWS(read_d3d9_shader(shader(vs(2, 0), {op(Opcode::kDefI, {dst(R::kConst, 0), 0, 0, 0, 0})})), FormatError);
  CHECK_THROWS(read_d3d9_shader(shader(vs(2, 0), {op(Opcode::kDefB, {dst(R::kConstInt, 0), 1})})), FormatError);
  CHECK_THROWS(read_d3d9_shader(shader(vs(2, 0), {op(Opcode::kDcl, {0x80000000})})), FormatError);
  CHECK_THROWS(read_d3d9_shader(shader(ps(2, 0), {dcl(dst(R::kSampler, 0), 0, 0, 1)})), FormatError);
  CHECK_THROWS(read_d3d9_shader(shader(vs(2, 0), {dcl(dst(R::kInput, 0), 14)})), FormatError);
}

}  // namespace

int main() {
  test_vertex_shader();
  test_pixel_shader();
  test_rejects();
  return check_result();
}
