#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace spode::shaders {

// A reader for compiled Direct3D 9 shaders of shader models 2 and 3, the
// form in which the original game keeps its shaders. It follows the public
// description of the format (the Windows driver kit's "Direct3D shader codes"
// and the D3DSIO_ and D3DSPR_ names of d3d9types.h). It splits a shader into
// declarations, constants and instructions and gives no meaning to them.

enum class Stage : std::uint8_t { kVertex, kPixel };

// Instruction numbers as Direct3D gives them. The reader accepts the numbers
// named here and no others; the names are those of the shader assembly language.
enum class Opcode : std::uint16_t {
  kNop = 0, kMov, kAdd, kSub, kMad, kMul, kRcp, kRsq, kDp3, kDp4, kMin, kMax, kSlt, kSge, kExp, kLog, kLit, kDst,
  kLrp, kFrc, kM4x4, kM4x3, kM3x4, kM3x3, kM3x2, kCall, kCallNz, kLoop, kRet, kEndLoop, kLabel, kDcl, kPow, kCrs,
  kSgn, kAbs, kNrm, kSinCos, kRep, kEndRep, kIf, kIfC, kElse, kEndIf, kBreak, kBreakC, kMovA, kDefB, kDefI,
  kTexKill = 65, kTexLd = 66, kExpP = 78, kLogP = 79, kDef = 81, kCmp = 88, kDp2Add = 90, kDsX, kDsY, kTexLdD,
  kSetP, kTexLdL, kBreakP,
};

// Register kinds. Two numbers mean different things in the two stages:
// 3 is the address register a0 of a vertex shader and a texture coordinate tN
// of a pixel shader before model 3, and 6 is a texture coordinate output oTn
// of a vertex shader before model 3 and any output oN from model 3 on.
enum class RegisterType : std::uint8_t {
  kTemp = 0, kInput, kConst, kAddressOrTexture, kRasterOut, kAttributeOut, kOutput, kConstInt, kColorOut, kDepthOut,
  kSampler, kConst2, kConst3, kConst4, kConstBool, kLoop, kTempFloat16, kMisc, kLabel, kPredicate,
};

struct Register {
  RegisterType type = RegisterType::kTemp;
  std::uint16_t number = 0;
  bool operator==(const Register&) const = default;
};

enum class SourceModifier : std::uint8_t { kNone = 0, kNegate = 1, kAbs = 11, kAbsNegate = 12, kNot = 13 };

struct Source {
  Register reg;
  // For each of x, y, z and w of the value read, which component of the register it is (0 to 3).
  std::array<std::uint8_t, 4> swizzle{0, 1, 2, 3};
  SourceModifier modifier = SourceModifier::kNone;
  // Set for c[a0.x + n] and the like: the register whose component is added to the number.
  struct Relative {
    Register reg;
    std::uint8_t component = 0;
    bool operator==(const Relative&) const = default;
  };
  std::optional<Relative> relative;
  bool operator==(const Source&) const = default;
};

struct Destination {
  Register reg;
  std::uint8_t write_mask = 0xF;  // bit 0 is x, bit 3 is w
  bool saturate = false;
  bool partial_precision = false;
  bool centroid = false;
  bool operator==(const Destination&) const = default;
};

struct Instruction {
  Opcode opcode = Opcode::kNop;
  // Bits 16 to 23 of the instruction's first token: the comparison of ifc, breakc and setp, the kind of texld.
  std::uint8_t control = 0;
  std::optional<Destination> destination;
  std::vector<Source> sources;
  bool operator==(const Instruction&) const = default;
};

enum class Usage : std::uint8_t {
  kPosition = 0, kBlendWeight, kBlendIndices, kNormal, kPointSize, kTexCoord, kTangent, kBinormal, kTessFactor,
  kPositionT, kColor, kFog, kDepth, kSample,
};
enum class SamplerType : std::uint8_t { kNone = 0, k2d = 2, kCube = 3, kVolume = 4 };

// A dcl instruction. For a sampler, sampler_type is set and the usage means
// nothing. A pixel shader before model 3 declares its inputs without a usage,
// so there it reads kPosition 0 whatever the input is.
struct Declaration {
  Destination reg;
  Usage usage = Usage::kPosition;
  std::uint8_t usage_index = 0;
  SamplerType sampler_type = SamplerType::kNone;
  bool operator==(const Declaration&) const = default;
};

// Constants a shader defines for itself with def, defi and defb.
struct FloatConstant {
  std::uint16_t number = 0;
  std::array<float, 4> value{};
  bool operator==(const FloatConstant&) const = default;
};
struct IntConstant {
  std::uint16_t number = 0;
  std::array<std::int32_t, 4> value{};
  bool operator==(const IntConstant&) const = default;
};
struct BoolConstant {
  std::uint16_t number = 0;
  bool value = false;
  bool operator==(const BoolConstant&) const = default;
};

struct Shader {
  Stage stage = Stage::kVertex;
  std::uint8_t major = 0;
  std::uint8_t minor = 0;
  std::vector<Declaration> declarations;
  std::vector<FloatConstant> float_constants;
  std::vector<IntConstant> int_constants;
  std::vector<BoolConstant> bool_constants;
  // Every other instruction, in order. Comments are dropped.
  std::vector<Instruction> instructions;
  bool operator==(const Shader&) const = default;
};

// Reads a compiled shader. Throws formats::FormatError if the bytecode is not
// a vertex or pixel shader of model 2 or 3, is cut short, does not end with
// the end token, or uses something this reader does not handle: an instruction
// number it does not know, a predicated instruction, a destination with
// relative addressing or a result shift, a modifier outside the lists above,
// or a def, defi or defb of a register of the wrong kind.
Shader read_d3d9_shader(std::span<const std::uint8_t> bytecode);

}  // namespace spode::shaders
