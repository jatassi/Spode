#include "spode/shaders/d3d9_bytecode.hpp"

#include <cstring>
#include <string>

#include "spode/formats/format_error.hpp"

namespace spode::shaders {

namespace {

using formats::FormatError;

constexpr std::uint32_t kEndToken = 0x0000FFFF;
constexpr std::uint16_t kCommentOpcode = 0xFFFE;
constexpr std::uint32_t kPredicatedBit = 1u << 28;
constexpr std::uint32_t kRelativeBit = 1u << 13;

[[noreturn]] void fail(const std::string& what) { throw FormatError("d3d9 shader: " + what); }

// The tokens of a shader: 32-bit little-endian words.
class Tokens {
 public:
  explicit Tokens(std::span<const std::uint8_t> bytes) : bytes_(bytes) {
    if (bytes.size() % 4 != 0) fail("the size is not a multiple of four bytes");
  }
  bool done() const { return at_ == bytes_.size(); }
  std::size_t left() const { return (bytes_.size() - at_) / 4; }
  std::uint32_t next() {
    if (done()) fail("the bytecode ends early");
    const std::uint8_t* p = bytes_.data() + at_;
    at_ += 4;
    return p[0] | (p[1] << 8) | (p[2] << 16) | (std::uint32_t{p[3]} << 24);
  }
  void skip(std::size_t count) {
    if (count > left()) fail("the bytecode ends early");
    at_ += count * 4;
  }

 private:
  std::span<const std::uint8_t> bytes_;
  std::size_t at_ = 0;
};

Register get_register(std::uint32_t token) {
  const std::uint32_t type = ((token >> 28) & 0x7) | ((token >> 8) & 0x18);
  if (type > static_cast<std::uint32_t>(RegisterType::kPredicate)) fail("unknown register type " + std::to_string(type));
  return {static_cast<RegisterType>(type), static_cast<std::uint16_t>(token & 0x7FF)};
}

Destination get_destination(std::uint32_t token) {
  if ((token & kRelativeBit) != 0) fail("a destination with relative addressing is not supported");
  if (((token >> 24) & 0xF) != 0) fail("a destination with a result shift is not supported");
  const std::uint32_t modifiers = (token >> 20) & 0xF;
  if ((modifiers & 0x8) != 0) fail("unknown destination modifier");
  Destination d;
  d.reg = get_register(token);
  d.write_mask = (token >> 16) & 0xF;
  d.saturate = (modifiers & 0x1) != 0;
  d.partial_precision = (modifiers & 0x2) != 0;
  d.centroid = (modifiers & 0x4) != 0;
  return d;
}

// Reads a source, which is two tokens if it uses relative addressing.
Source get_source(Tokens& in) {
  const std::uint32_t token = in.next();
  Source s;
  s.reg = get_register(token);
  for (unsigned i = 0; i < 4; ++i) s.swizzle[i] = (token >> (16 + 2 * i)) & 0x3;
  const std::uint32_t modifier = (token >> 24) & 0xF;
  switch (static_cast<SourceModifier>(modifier)) {
    case SourceModifier::kNone:
    case SourceModifier::kNegate:
    case SourceModifier::kAbs:
    case SourceModifier::kAbsNegate:
    case SourceModifier::kNot:
      s.modifier = static_cast<SourceModifier>(modifier);
      break;
    default:
      fail("source modifier " + std::to_string(modifier) + " is not supported");
  }
  if ((token & kRelativeBit) != 0) {
    const std::uint32_t relative = in.next();
    s.relative = Source::Relative{get_register(relative), static_cast<std::uint8_t>((relative >> 16) & 0x3)};
  }
  return s;
}

// True for the instructions whose first parameter is not a destination.
bool has_no_destination(Opcode opcode) {
  switch (opcode) {
    case Opcode::kNop: case Opcode::kCall: case Opcode::kCallNz: case Opcode::kLoop: case Opcode::kRet:
    case Opcode::kEndLoop: case Opcode::kLabel: case Opcode::kRep: case Opcode::kEndRep: case Opcode::kIf:
    case Opcode::kIfC: case Opcode::kElse: case Opcode::kEndIf: case Opcode::kBreak: case Opcode::kBreakC:
    case Opcode::kBreakP:
      return true;
    default:
      return false;
  }
}

bool is_known(std::uint32_t opcode) {
  if (opcode <= static_cast<std::uint32_t>(Opcode::kDefI)) return true;
  switch (static_cast<Opcode>(opcode)) {
    case Opcode::kTexKill: case Opcode::kTexLd: case Opcode::kExpP: case Opcode::kLogP: case Opcode::kDef:
    case Opcode::kCmp: case Opcode::kDp2Add: case Opcode::kDsX: case Opcode::kDsY: case Opcode::kTexLdD:
    case Opcode::kSetP: case Opcode::kTexLdL: case Opcode::kBreakP:
      return true;
    default:
      return false;
  }
}

// The number of the register a def, defi or defb defines, which must be of the given type.
std::uint16_t get_defined(std::uint32_t token, RegisterType type) {
  const Destination d = get_destination(token);
  if (d.reg.type != type) fail("a definition of a register of the wrong kind");
  return d.reg.number;
}

Declaration get_declaration(Tokens& in) {
  const std::uint32_t what = in.next();
  Declaration d;
  d.reg = get_destination(in.next());
  if (d.reg.reg.type == RegisterType::kSampler) {
    const std::uint32_t type = (what >> 27) & 0xF;
    if (type != 2 && type != 3 && type != 4) fail("unknown sampler type " + std::to_string(type));
    d.sampler_type = static_cast<SamplerType>(type);
  } else {
    const std::uint32_t usage = what & 0x1F;
    if (usage > static_cast<std::uint32_t>(Usage::kSample)) fail("unknown usage " + std::to_string(usage));
    d.usage = static_cast<Usage>(usage);
    d.usage_index = (what >> 16) & 0xF;
  }
  return d;
}

}  // namespace

Shader read_d3d9_shader(std::span<const std::uint8_t> bytecode) {
  Tokens in(bytecode);
  const std::uint32_t version = in.next();
  Shader shader;
  if (version >> 16 == 0xFFFE) {
    shader.stage = Stage::kVertex;
  } else if (version >> 16 == 0xFFFF) {
    shader.stage = Stage::kPixel;
  } else {
    fail("the first token is not a shader version");
  }
  shader.major = (version >> 8) & 0xFF;
  shader.minor = version & 0xFF;
  // Before model 2 an instruction does not say how long it is.
  if (shader.major != 2 && shader.major != 3) fail("only shader models 2 and 3 are supported");

  for (;;) {
    const std::uint32_t token = in.next();
    if (token == kEndToken) break;
    const std::uint32_t number = token & 0xFFFF;
    if (number == kCommentOpcode) {
      in.skip((token >> 16) & 0x7FFF);
      continue;
    }
    if (!is_known(number)) fail("unknown instruction " + std::to_string(number));
    if ((token & kPredicatedBit) != 0) fail("predicated instructions are not supported");
    const Opcode opcode = static_cast<Opcode>(number);
    const std::size_t length = (token >> 24) & 0xF;
    if (length > in.left()) fail("the bytecode ends early");
    const std::size_t end = in.left() - length;
    const auto check_length = [&](std::size_t expected) {
      if (length != expected) fail("a definition or declaration has the wrong length");
    };

    if (opcode == Opcode::kDcl) {
      check_length(2);
      shader.declarations.push_back(get_declaration(in));
    } else if (opcode == Opcode::kDef) {
      check_length(5);
      FloatConstant c;
      c.number = get_defined(in.next(), RegisterType::kConst);
      for (float& value : c.value) {
        const std::uint32_t bits = in.next();
        std::memcpy(&value, &bits, sizeof value);
      }
      shader.float_constants.push_back(c);
    } else if (opcode == Opcode::kDefI) {
      check_length(5);
      IntConstant c;
      c.number = get_defined(in.next(), RegisterType::kConstInt);
      for (std::int32_t& value : c.value) value = static_cast<std::int32_t>(in.next());
      shader.int_constants.push_back(c);
    } else if (opcode == Opcode::kDefB) {
      check_length(2);
      BoolConstant c;
      c.number = get_defined(in.next(), RegisterType::kConstBool);
      c.value = in.next() != 0;
      shader.bool_constants.push_back(c);
    } else {
      Instruction instruction;
      instruction.opcode = opcode;
      instruction.control = (token >> 16) & 0xFF;
      if (length > 0 && !has_no_destination(opcode)) instruction.destination = get_destination(in.next());
      while (in.left() > end) instruction.sources.push_back(get_source(in));
      // A relative source at the end of an instruction that is too short reads past it.
      if (in.left() != end) fail("an instruction is shorter than its parameters");
      shader.instructions.push_back(std::move(instruction));
    }
  }
  if (!in.done()) fail("bytes follow the end token");
  return shader;
}

}  // namespace spode::shaders
