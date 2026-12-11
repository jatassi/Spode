#include "spode/shaders/d3d9_to_wgsl.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <map>
#include <set>
#include <sstream>

namespace spode::shaders {

namespace {

[[noreturn]] void fail(const std::string& what) { throw TranslateError("d3d9 to wgsl: " + what); }

std::string number(unsigned value) { return std::to_string(value); }

// A float as a WGSL literal that reads back as the same float.
std::string literal(float value) {
  if (!std::isfinite(value)) fail("a constant that is not a finite number");
  // Nine digits tell floats apart, but can round the largest ones up past what a float holds,
  // which WGSL rejects; seventeen digits give the float's own value.
  char text[32];
  for (const int digits : {9, 17}) {
    std::snprintf(text, sizeof text, "%.*g", digits, static_cast<double>(value));
    const double read_back = std::strtod(text, nullptr);
    if (std::abs(read_back) <= std::numeric_limits<float>::max() && static_cast<float>(read_back) == value) break;
  }
  std::string out = text;
  if (out.find_first_of(".en") == std::string::npos) out += ".0";
  return out;
}

const char* instruction_name(Opcode opcode) {
  switch (opcode) {
    case Opcode::kCall: case Opcode::kCallNz: case Opcode::kLabel: case Opcode::kRet: return "a subroutine";
    case Opcode::kBreak: case Opcode::kBreakC: case Opcode::kBreakP: return "break";
    case Opcode::kSetP: return "setp";
    case Opcode::kIf: return "if on a bool constant";
    case Opcode::kTexLdD: return "texldd";
    case Opcode::kTexLdL: return "texldl";
    case Opcode::kDsX: case Opcode::kDsY: return "dsx or dsy";
    case Opcode::kM4x4: case Opcode::kM4x3: case Opcode::kM3x4: case Opcode::kM3x3: case Opcode::kM3x2: return "a matrix product";
    case Opcode::kCrs: return "crs";
    case Opcode::kSgn: return "sgn";
    case Opcode::kDst: return "dst";
    default: return nullptr;
  }
}

class Translator {
 public:
  explicit Translator(const Shader& shader) : shader_(shader), vertex_(shader.stage == Stage::kVertex) {}

  Translation run() {
    for (const FloatConstant& c : shader_.float_constants) float_constants_[c.number] = c.value;
    for (const IntConstant& c : shader_.int_constants) int_constants_[c.number] = c.value;
    if (!shader_.bool_constants.empty()) fail("bool constants are not supported");
    for (const Declaration& d : shader_.declarations) declare(d);
    if (vertex_ && shader_.major < 3) declare_model_2_outputs();
    for (const Instruction& instruction : shader_.instructions) translate(instruction);
    if (depth_ != 1) fail("a block is not closed");
    return finish();
  }

 private:
  // ---- Declarations ----

  // The location that a value passed between the stages gets.
  static unsigned link_location(Usage usage, unsigned index) {
    if (usage == Usage::kTexCoord && index < 8) return index;
    if (usage == Usage::kColor && index < 2) return 8 + index;
    fail("a value of usage " + number(static_cast<unsigned>(usage)) + ", index " + number(index) +
         " is passed between the stages");
  }

  void add_link(const std::string& name, Usage usage, unsigned index) {
    const unsigned location = link_location(usage, index);
    if (name == position_ || is_link(name)) fail("a register with two usages");
    if (!links_.emplace(location, Link{name, usage, static_cast<std::uint8_t>(index)}).second) {
      fail("two registers have the same usage");
    }
  }

  void declare(const Declaration& d) {
    const Register reg = d.reg.reg;
    const std::string n = number(reg.number);
    if (reg.type == RegisterType::kSampler) {
      if (vertex_) fail("a texture in a vertex shader");
      if (d.sampler_type == SamplerType::kVolume) fail("a volume texture");
      if (d.sampler_type == SamplerType::kNone) fail("a sampler without a texture type");
      if (reg.number > 15) fail("sampler " + n);
      textures_[reg.number] = d.sampler_type;
    } else if (vertex_ && reg.type == RegisterType::kInput) {
      if (reg.number > 15) fail("vertex input " + n);
      vertex_inputs_[reg.number] = Translation::Attribute{reg.number, d.usage, d.usage_index};
    } else if (vertex_ && reg.type == RegisterType::kOutput && shader_.major >= 3) {
      if (d.usage == Usage::kPosition && d.usage_index == 0) {
        if (!position_.empty()) fail("two registers have the same usage");
        if (is_link("o" + n)) fail("a register with two usages");
        position_ = "o" + n;
      } else {
        add_link("o" + n, d.usage, d.usage_index);
      }
    } else if (!vertex_ && reg.type == RegisterType::kInput && shader_.major >= 3) {
      add_link("v" + n, d.usage, d.usage_index);
    } else if (!vertex_ && reg.type == RegisterType::kInput) {
      add_link("v" + n, Usage::kColor, reg.number);
    } else if (!vertex_ && reg.type == RegisterType::kAddressOrTexture && shader_.major < 3) {
      add_link("t" + n, Usage::kTexCoord, reg.number);
    } else {
      fail("a declaration of register type " + number(static_cast<unsigned>(reg.type)));
    }
  }

  // Before model 3 a vertex shader's outputs have fixed names and no declarations.
  void declare_model_2_outputs() {
    for (const Instruction& instruction : shader_.instructions) {
      if (!instruction.destination) continue;
      const Register reg = instruction.destination->reg;
      const std::string name = output_name(reg);
      if (name.empty() || name == position_ || std::any_of(links_.begin(), links_.end(), [&](const auto& link) {
            return link.second.name == name;
          })) {
        continue;
      }
      if (reg.type == RegisterType::kRasterOut) {
        position_ = name;
      } else {
        add_link(name, reg.type == RegisterType::kAttributeOut ? Usage::kColor : Usage::kTexCoord, reg.number);
      }
    }
  }

  // The name of a vertex shader's output register, or empty if the register is not one.
  std::string output_name(Register reg) const {
    if (!vertex_) return {};
    const std::string n = number(reg.number);
    if (shader_.major >= 3) return reg.type == RegisterType::kOutput ? "o" + n : std::string();
    switch (reg.type) {
      case RegisterType::kRasterOut:
        if (reg.number != 0) fail("a fog or point size output");
        return "oPos";
      case RegisterType::kAttributeOut: return "oD" + n;
      case RegisterType::kOutput: return "oT" + n;
      default: return {};
    }
  }

  bool is_link(const std::string& name) const {
    return std::any_of(links_.begin(), links_.end(), [&](const auto& link) { return link.second.name == name; });
  }

  // ---- Operands ----

  // The WGSL name of a register that can be read or written whole.
  std::string register_name(Register reg, bool writing) {
    const std::string n = number(reg.number);
    switch (reg.type) {
      case RegisterType::kTemp:
        temps_.insert(reg.number);
        return "r" + n;
      case RegisterType::kInput:
        if (writing) break;
        if (vertex_ ? !vertex_inputs_.contains(reg.number) : !is_link("v" + n)) fail("input v" + n + " is not declared");
        return "input.v" + n;
      case RegisterType::kAddressOrTexture:
        if (vertex_) {
          if (reg.number != 0) break;
          uses_a0_ = true;
          return "a0";
        }
        if (writing || shader_.major >= 3) break;
        if (!is_link("t" + n)) fail("input t" + n + " is not declared");
        return "input.t" + n;
      case RegisterType::kColorOut:
        if (!writing || vertex_) break;
        if (reg.number != 0) fail("more than one render target");
        return "oC0";
      case RegisterType::kDepthOut: fail("a depth output");
      case RegisterType::kMisc: fail("vPos or vFace");
      case RegisterType::kRasterOut:
      case RegisterType::kAttributeOut:
      case RegisterType::kOutput: {
        const std::string name = output_name(reg);
        if (!writing || name.empty()) break;
        if (name != position_ && !is_link(name)) fail("output " + name + " is not declared");
        return name;
      }
      default: break;
    }
    fail(std::string(writing ? "a write to" : "a read of") + " register type " + number(static_cast<unsigned>(reg.type)));
  }

  // A source as a vec4f expression that a swizzle can follow.
  std::string load(const Source& s) {
    std::string value;
    if (s.reg.type == RegisterType::kConst) {
      const unsigned count = vertex_ ? kVertexConstantCount : kPixelConstantCount;
      if (s.reg.number >= count) fail("constant c" + number(s.reg.number));
      if (s.relative) {
        value = "constants[" + relative_index(*s.relative) + " + " + number(s.reg.number) + "]";
        uses_constants_ = true;
      } else if (float_constants_.contains(s.reg.number)) {
        value = "c" + number(s.reg.number);
      } else {
        value = "constants[" + number(s.reg.number) + "]";
        uses_constants_ = true;
      }
    } else {
      if (s.relative) fail("relative addressing of a register that is not a float constant");
      value = register_name(s.reg, false);
      if (value == "a0") fail("a read of a0 as a value");
    }
    static constexpr char kLetters[] = "xyzw";
    if (s.swizzle != std::array<std::uint8_t, 4>{0, 1, 2, 3}) {
      value += '.';
      for (const std::uint8_t component : s.swizzle) value += kLetters[component];
    }
    switch (s.modifier) {
      case SourceModifier::kNone: return value;
      case SourceModifier::kNegate: return "(-" + value + ")";
      case SourceModifier::kAbs: return "abs(" + value + ")";
      case SourceModifier::kAbsNegate: return "(-abs(" + value + "))";
      case SourceModifier::kNot: break;
    }
    fail("the not modifier");
  }

  // The integer added to a constant's number: a component of a0, or the loop counter aL.
  std::string relative_index(const Source::Relative& relative) {
    if (!vertex_) fail("relative addressing in a pixel shader");
    if (relative.reg == Register{RegisterType::kAddressOrTexture, 0}) {
      uses_a0_ = true;
      return std::string("a0.") + "xyzw"[relative.component];
    }
    if (relative.reg == Register{RegisterType::kLoop, 0}) {
      if (loop_counters_.empty()) fail("aL outside a loop");
      return loop_counters_.back();
    }
    fail("relative addressing by register type " + number(static_cast<unsigned>(relative.reg.type)));
  }

  void line(const std::string& text) { body_ << std::string(2 * depth_, ' ') << text << '\n'; }

  // Writes a vec4 expression to the instruction's destination, under its write mask.
  void store(const Destination& d, std::string value, bool mova = false) {
    const std::string name = register_name(d.reg, true);
    if (name == "a0") {
      if (!mova || d.saturate) fail("a write to a0 other than by a plain mova");
      value = "vec4i(round(" + value + "))";
    } else if (d.saturate) {
      value = "saturate(" + value + ")";
    }
    if (d.write_mask == 0xF) {
      line(name + " = " + value + ";");
      return;
    }
    std::string mask;
    for (unsigned i = 0; i < 4; ++i) mask += std::string(i == 0 ? "" : ", ") + ((d.write_mask >> i) & 1 ? "true" : "false");
    line(name + " = select(" + name + ", " + value + ", vec4<bool>(" + mask + "));");
  }

  // ---- Instructions ----

  static const char* comparison(unsigned control) {
    static constexpr const char* kOperators[] = {nullptr, ">", "==", ">=", "<", "!=", "<="};
    if (control < 1 || control > 6) fail("an unknown comparison");
    return kOperators[control];
  }

  // The count, start and step of a rep or loop, which must be a constant the shader defines.
  const std::array<std::int32_t, 4>& loop_constant(const Source& s) const {
    const auto found = int_constants_.find(s.reg.number);
    if (s.reg.type != RegisterType::kConstInt || found == int_constants_.end()) {
      fail("a loop whose count the shader does not define");
    }
    return found->second;
  }

  void open_loop(const Instruction& in) {
    const std::string id = number(++loop_count_);
    const auto& constant = loop_constant(in.sources.back());
    if (in.opcode == Opcode::kLoop) {
      line("var aL" + id + " = " + std::to_string(constant[1]) + ";");
      loop_counters_.push_back("aL" + id);
      loop_steps_.push_back("aL" + id + " += " + std::to_string(constant[2]) + ";");
    } else {
      loop_steps_.emplace_back();
    }
    line("for (var i" + id + " = 0; i" + id + " < " + std::to_string(constant[0]) + "; i" + id + " += 1) {");
    blocks_.push_back(in.opcode);
    ++depth_;
  }

  void close(Opcode opener) {
    if (blocks_.empty() || blocks_.back() != opener) fail("a block is closed that was not opened");
    blocks_.pop_back();
    if (opener != Opcode::kIfC) {
      if (!loop_steps_.back().empty()) line(loop_steps_.back());
      loop_steps_.pop_back();
      if (opener == Opcode::kLoop) loop_counters_.pop_back();
    }
    --depth_;
    line("}");
  }

  void sample(const Instruction& in) {
    const Source& sampler = in.sources[1];
    const auto texture = textures_.find(sampler.reg.number);
    if (sampler.reg.type != RegisterType::kSampler || texture == textures_.end()) fail("texld without a declared sampler");
    if (in.control > 1) fail("texld with a bias");
    const std::string components = texture->second == SamplerType::kCube ? ".xyz" : ".xy";
    const std::string at = load(in.sources[0]);
    const std::string n = number(sampler.reg.number);
    const std::string coordinates = in.control == 1 ? "(" + at + components + " / " + at + ".w)" : at + components;
    std::string result = "textureSample(t" + n + ", s" + n + ", " + coordinates + ")";
    if (sampler.swizzle != std::array<std::uint8_t, 4>{0, 1, 2, 3}) {  // model 3 lets the sampler swizzle the result
      result += '.';
      for (const std::uint8_t component : sampler.swizzle) result += "xyzw"[component];
    }
    samples_ = true;
    store(*in.destination, result);
  }

  void translate(const Instruction& in) {
    const auto expect = [&](std::size_t sources, bool destination = true) {
      if (in.sources.size() != sources || in.destination.has_value() != destination) fail("an instruction with the wrong parameters");
    };
    const auto s = [&](std::size_t i) { return load(in.sources[i]); };
    switch (in.opcode) {
      case Opcode::kNop: return;
      case Opcode::kMov:
        expect(1);
        return store(*in.destination, s(0));
      case Opcode::kMovA:
        expect(1);
        if (!vertex_ || in.destination->reg != Register{RegisterType::kAddressOrTexture, 0}) fail("mova to a register other than a0");
        return store(*in.destination, s(0), true);
      case Opcode::kAdd: expect(2); return store(*in.destination, s(0) + " + " + s(1));
      case Opcode::kSub: expect(2); return store(*in.destination, s(0) + " - " + s(1));
      case Opcode::kMul: expect(2); return store(*in.destination, s(0) + " * " + s(1));
      case Opcode::kMad: expect(3); return store(*in.destination, s(0) + " * " + s(1) + " + " + s(2));
      case Opcode::kLrp: expect(3); return store(*in.destination, s(0) + " * (" + s(1) + " - " + s(2) + ") + " + s(2));
      case Opcode::kRcp: expect(1); return store(*in.destination, "1.0 / " + s(0));
      case Opcode::kRsq: expect(1); return store(*in.destination, "inverseSqrt(abs(" + s(0) + "))");
      case Opcode::kDp3: expect(2); return store(*in.destination, "vec4f(dot(" + s(0) + ".xyz, " + s(1) + ".xyz))");
      case Opcode::kDp4: expect(2); return store(*in.destination, "vec4f(dot(" + s(0) + ", " + s(1) + "))");
      case Opcode::kDp2Add:
        expect(3);
        return store(*in.destination, "vec4f(dot(" + s(0) + ".xy, " + s(1) + ".xy) + " + s(2) + ".x)");
      case Opcode::kMin: expect(2); return store(*in.destination, "min(" + s(0) + ", " + s(1) + ")");
      case Opcode::kMax: expect(2); return store(*in.destination, "max(" + s(0) + ", " + s(1) + ")");
      case Opcode::kSlt: expect(2); return store(*in.destination, "vec4f(" + s(0) + " < " + s(1) + ")");
      case Opcode::kSge: expect(2); return store(*in.destination, "vec4f(" + s(0) + " >= " + s(1) + ")");
      case Opcode::kCmp: expect(3); return store(*in.destination, "select(" + s(2) + ", " + s(1) + ", " + s(0) + " >= vec4f(0.0))");
      case Opcode::kExp: case Opcode::kExpP: expect(1); return store(*in.destination, "exp2(" + s(0) + ")");
      case Opcode::kLog: case Opcode::kLogP: expect(1); return store(*in.destination, "log2(abs(" + s(0) + "))");
      case Opcode::kPow: expect(2); return store(*in.destination, "pow(abs(" + s(0) + "), " + s(1) + ")");
      case Opcode::kFrc: expect(1); return store(*in.destination, "fract(" + s(0) + ")");
      case Opcode::kAbs: expect(1); return store(*in.destination, "abs(" + s(0) + ")");
      case Opcode::kNrm: expect(1); return store(*in.destination, s(0) + " * inverseSqrt(dot(" + s(0) + ".xyz, " + s(0) + ".xyz))");
      case Opcode::kLit:
        expect(1);
        uses_lit_ = true;
        return store(*in.destination, "d3d_lit(" + s(0) + ")");
      case Opcode::kSinCos:
        // Model 2 passes two constants more, which hold the series it was computed with.
        if (in.sources.size() != (shader_.major >= 3 ? 1u : 3u) || !in.destination) fail("an instruction with the wrong parameters");
        if ((in.destination->write_mask & 0xC) != 0) fail("sincos writing z or w");
        return store(*in.destination, "vec4f(cos(" + s(0) + ".x), sin(" + s(0) + ".x), 0.0, 0.0)");
      case Opcode::kTexKill: {
        if (vertex_ || !in.sources.empty() || !in.destination) fail("an instruction with the wrong parameters");
        if (in.destination->write_mask != 0xF) fail("texkill with a write mask");
        Source value;
        value.reg = in.destination->reg;
        return line("if (any(" + load(value) + " < vec4f(0.0))) { discard; }");
      }
      case Opcode::kTexLd:
        expect(2);
        if (vertex_) fail("a texture in a vertex shader");
        return sample(in);
      case Opcode::kIfC:
        expect(2, false);
        line(std::string("if (") + s(0) + ".x " + comparison(in.control) + " " + s(1) + ".x) {");
        blocks_.push_back(Opcode::kIfC);
        ++depth_;
        return;
      case Opcode::kElse:
        expect(0, false);
        if (blocks_.empty() || blocks_.back() != Opcode::kIfC) fail("else outside an if, or a second else");
        blocks_.back() = Opcode::kElse;
        --depth_;
        line("} else {");
        ++depth_;
        return;
      case Opcode::kEndIf:
        expect(0, false);
        if (!blocks_.empty() && blocks_.back() == Opcode::kElse) blocks_.back() = Opcode::kIfC;
        return close(Opcode::kIfC);
      case Opcode::kRep: expect(1, false); return open_loop(in);
      case Opcode::kLoop: expect(2, false); return open_loop(in);
      case Opcode::kEndRep: expect(0, false); return close(Opcode::kRep);
      case Opcode::kEndLoop: expect(0, false); return close(Opcode::kLoop);
      default: break;
    }
    const char* name = instruction_name(in.opcode);
    fail(name ? std::string(name) + " is not supported"
              : "instruction " + number(static_cast<unsigned>(in.opcode)) + " is not supported");
  }

  // ---- The module ----

  Translation finish() {
    Translation result;
    std::ostringstream out;
    if (samples_) out << "diagnostic(off, derivative_uniformity);\n\n";
    if (uses_constants_) {
      out << "@group(0) @binding(" << (vertex_ ? 0 : 1) << ") var<uniform> constants: array<vec4f, "
          << (vertex_ ? kVertexConstantCount : kPixelConstantCount) << ">;\n";
    }
    for (const auto& [n, type] : textures_) {
      out << "@group(1) @binding(" << 2 * n << ") var t" << n << ": "
          << (type == SamplerType::kCube ? "texture_cube<f32>" : "texture_2d<f32>") << ";\n"
          << "@group(1) @binding(" << 2 * n + 1 << ") var s" << n << ": sampler;\n";
      result.textures.push_back({n, type});
    }
    if (uses_lit_) {
      out << "\nfn d3d_lit(s: vec4f) -> vec4f {\n"
             "  var specular = 0.0;\n"
             "  if (s.x > 0.0 && s.y > 0.0) { specular = pow(s.y, clamp(s.w, -127.9961, 127.9961)); }\n"
             "  return vec4f(1.0, max(s.x, 0.0), specular, 1.0);\n"
             "}\n";
    }
    for (const auto& [location, link] : links_) result.links.push_back({location, link.usage, link.usage_index});

    // The inputs: a vertex shader's vertex attributes, a pixel shader's links.
    const bool no_inputs = vertex_ ? vertex_inputs_.empty() : links_.empty();
    if (!no_inputs) out << "\nstruct Input {\n";
    if (vertex_) {
      for (const auto& [n, attribute] : vertex_inputs_) {
        out << "  @location(" << n << ") v" << n << ": vec4f,\n";
        result.vertex_inputs.push_back(attribute);
      }
    } else {
      for (const auto& [location, link] : links_) out << "  @location(" << location << ") " << link.name << ": vec4f,\n";
    }
    if (!no_inputs) out << "}\n";

    std::string returned;
    if (vertex_) {
      if (position_.empty()) fail("a vertex shader without a position");
      out << "struct Output {\n  @builtin(position) " << position_ << ": vec4f,\n";
      returned = "Output(" + position_;
      for (const auto& [location, link] : links_) {
        out << "  @location(" << location << ") " << link.name << ": vec4f,\n";
        const bool clamped = shader_.major < 3 && link.usage == Usage::kColor;
        returned += ", " + (clamped ? "saturate(" + link.name + ")" : link.name);
      }
      returned += ")";
      out << "}\n\n@vertex fn main(" << (no_inputs ? "" : "input: Input") << ") -> Output {\n  var " << position_ << ": vec4f;\n";
      for (const auto& [location, link] : links_) {
        // Direct3D fills in (0, 0, 0, 1) where a shader before model 3 leaves a texture coordinate unwritten.
        const bool filled = shader_.major < 3 && link.usage == Usage::kTexCoord;
        out << "  var " << link.name << (filled ? " = vec4f(0.0, 0.0, 0.0, 1.0);\n" : ": vec4f;\n");
      }
    } else {
      returned = "oC0";
      out << "\n@fragment fn main(" << (no_inputs ? "" : "input: Input") << ") -> @location(0) vec4f {\n  var oC0: vec4f;\n";
    }
    for (const std::uint16_t n : temps_) out << "  var r" << n << ": vec4f;\n";
    if (uses_a0_) out << "  var a0: vec4i;\n";
    // Values and not `const`, so that WGSL computes with them when the shader runs, as Direct3D does,
    // and does not refuse a shader for what a computation on constants alone comes to.
    for (const auto& [n, value] : float_constants_) {
      out << "  let c" << n << " = vec4f(" << literal(value[0]) << ", " << literal(value[1]) << ", " << literal(value[2])
          << ", " << literal(value[3]) << ");\n";
    }
    out << body_.str() << "  return " << returned << ";\n}\n";
    result.wgsl = out.str();
    return result;
  }

  struct Link {
    std::string name;
    Usage usage;
    std::uint8_t usage_index;
  };

  const Shader& shader_;
  const bool vertex_;
  std::map<std::uint16_t, std::array<float, 4>> float_constants_;
  std::map<std::uint16_t, std::array<std::int32_t, 4>> int_constants_;
  std::map<std::uint16_t, SamplerType> textures_;
  std::map<std::uint16_t, Translation::Attribute> vertex_inputs_;
  std::map<unsigned, Link> links_;  // by location
  std::string position_;            // the name of the vertex shader's position output
  std::set<std::uint16_t> temps_;
  bool uses_a0_ = false, uses_constants_ = false, uses_lit_ = false, samples_ = false;
  std::ostringstream body_;
  int depth_ = 1;
  std::vector<Opcode> blocks_;             // the open if (kElse once its else has come), rep and loop blocks
  std::vector<std::string> loop_counters_; // the aL variable of each open loop
  std::vector<std::string> loop_steps_;    // what each open rep or loop runs at its end
  unsigned loop_count_ = 0;
};

}  // namespace

Translation translate_to_wgsl(const Shader& shader) { return Translator(shader).run(); }

}  // namespace spode::shaders
