#include "spode/formats/shader_package.hpp"

#include <limits>
#include <stdexcept>

#include "spode/formats/smt_bytes.hpp"

namespace spode::formats {

void smt::put_size(Bytes& out, std::size_t size) {
  if (size > std::numeric_limits<std::uint32_t>::max()) throw std::invalid_argument("smt: too long for a 32-bit length");
  put_u32(out, static_cast<std::uint32_t>(size));
}

namespace {

using smt::Bytes;
using smt::put_sized;
using smt::put_size;
using smt::put_u16;
using smt::put_u32;
using smt::put_u8;
using smt::Reader;

constexpr std::uint8_t kEndOfEntries = 0xFF;
constexpr std::size_t kUniformSize = 12;
constexpr std::size_t kSelectorSize = 25;

ShaderUniform get_uniform(Reader& in) {
  ShaderUniform u;
  u.data_index = in.u16();
  u.unknown = in.u16();
  u.register_size = in.u16();
  u.register_index = in.u16();
  u.flags = in.u32();
  return u;
}
void put_uniform(Bytes& out, const ShaderUniform& u) {
  put_u16(out, u.data_index);
  put_u16(out, u.unknown);
  put_u16(out, u.register_size);
  put_u16(out, u.register_index);
  put_u32(out, u.flags);
}
std::vector<ShaderUniform> get_uniforms(Reader& in) {
  std::vector<ShaderUniform> uniforms(in.count(kUniformSize));
  for (ShaderUniform& u : uniforms) u = get_uniform(in);
  return uniforms;
}
void put_uniforms(Bytes& out, const std::vector<ShaderUniform>& uniforms) {
  put_size(out, uniforms.size());
  for (const ShaderUniform& u : uniforms) put_uniform(out, u);
}

ShaderHeader get_header(Reader& in) {
  ShaderHeader h;
  h.id = in.u32();
  for (std::uint32_t& value : h.unknown) value = in.u32();
  h.vertex_shader_version = in.u32();
  h.pixel_shader_version = in.u32();
  h.flags = in.u32();
  if ((h.flags & kShaderHasName) != 0) h.name = in.string();
  return h;
}
void put_header(Bytes& out, const ShaderHeader& h) {
  const bool has_name = (h.flags & kShaderHasName) != 0;
  if (!has_name && !h.name.empty()) throw std::invalid_argument("shader package: a shader has a name but not the flag for one");
  put_u32(out, h.id);
  for (const std::uint32_t value : h.unknown) put_u32(out, value);
  put_u32(out, h.vertex_shader_version);
  put_u32(out, h.pixel_shader_version);
  put_u32(out, h.flags);
  if (has_name) put_sized(out, h.name);
}

void put_entry_index(Bytes& out, std::uint8_t index) {
  if (index == kEndOfEntries) throw std::invalid_argument("shader package: an entry's index is 0xFF");
  put_u8(out, index);
}

std::vector<FragmentSelector> get_selectors(Reader& in) {
  std::vector<FragmentSelector> selectors(in.count(kSelectorSize));
  for (FragmentSelector& s : selectors) {
    s.check = in.u8();
    for (std::uint16_t& value : s.data) value = in.u16();
    s.vertex_usage_flags = in.u32();
    s.required_flags = in.u32();
    s.excluded_flags = in.u32();
    s.flags = in.u32();
    s.unknown = in.u8();
    s.fragment_index = in.u8();
  }
  return selectors;
}
void put_selectors(Bytes& out, const std::vector<FragmentSelector>& selectors) {
  put_size(out, selectors.size());
  for (const FragmentSelector& s : selectors) {
    put_u8(out, s.check);
    for (const std::uint16_t value : s.data) put_u16(out, value);
    put_u32(out, s.vertex_usage_flags);
    put_u32(out, s.required_flags);
    put_u32(out, s.excluded_flags);
    put_u32(out, s.flags);
    put_u8(out, s.unknown);
    put_u8(out, s.fragment_index);
  }
}

std::vector<AssembledShader> get_assembled(Reader& in) {
  // The smallest shader: its fragment indexes, two counts and its flags.
  std::vector<AssembledShader> shaders(in.count(32 + 12));
  for (AssembledShader& s : shaders) {
    for (std::uint8_t& index : s.fragment_indices) index = in.u8();
    s.bytecode = in.bytes();
    s.uniforms.resize(in.count(kUniformSize + 4));
    for (auto& u : s.uniforms) u.uniform = get_uniform(in);
    for (auto& u : s.uniforms) u.start_register = in.u32();
    s.data_flags = in.u32();
  }
  return shaders;
}
void put_assembled(Bytes& out, const std::vector<AssembledShader>& shaders) {
  put_size(out, shaders.size());
  for (const AssembledShader& s : shaders) {
    out.insert(out.end(), s.fragment_indices.begin(), s.fragment_indices.end());
    put_sized(out, s.bytecode);
    put_size(out, s.uniforms.size());
    for (const auto& u : s.uniforms) put_uniform(out, u.uniform);
    for (const auto& u : s.uniforms) put_u32(out, u.start_register);
    put_u32(out, s.data_flags);
  }
}

}  // namespace

ShaderPackage read_shader_package(std::span<const std::uint8_t> file) {
  Reader in(file, "shader package");
  if (in.u32() != kShaderPackageVersion) in.fail("only version 7 is supported");
  ShaderPackage package;

  // The smallest shader of either kind: a header without a name and the end of its entries.
  package.standard_shaders.resize(in.count(29));
  for (StandardShader& shader : package.standard_shaders) {
    shader.header = get_header(in);
    for (std::uint8_t index = in.u8(); index != kEndOfEntries; index = in.u8()) {
      StandardShaderEntry& entry = shader.entries.emplace_back();
      entry.index = index;
      entry.vertex_bytecode = in.bytes();
      entry.pixel_bytecode = in.bytes();
      entry.vertex_uniforms = get_uniforms(in);
      entry.pixel_uniforms = get_uniforms(in);
    }
  }

  package.builders.resize(in.count(29));
  for (ShaderBuilder& builder : package.builders) {
    builder.header = get_header(in);
    for (std::uint8_t index = in.u8(); index != kEndOfEntries; index = in.u8()) {
      ShaderBuilderEntry& entry = builder.entries.emplace_back();
      entry.index = index;
      entry.vertex_selectors = get_selectors(in);
      entry.pixel_selectors = get_selectors(in);
    }
  }

  package.unknown_before_vertex = in.u32();
  package.vertex_shaders = get_assembled(in);
  package.unknown_before_pixel = in.u32();
  package.pixel_shaders = get_assembled(in);
  package.name = in.string();
  in.expect_end();
  return package;
}

std::vector<std::uint8_t> write_shader_package(const ShaderPackage& package) {
  Bytes out;
  put_u32(out, kShaderPackageVersion);

  put_size(out, package.standard_shaders.size());
  for (const StandardShader& shader : package.standard_shaders) {
    put_header(out, shader.header);
    for (const StandardShaderEntry& entry : shader.entries) {
      put_entry_index(out, entry.index);
      put_sized(out, entry.vertex_bytecode);
      put_sized(out, entry.pixel_bytecode);
      put_uniforms(out, entry.vertex_uniforms);
      put_uniforms(out, entry.pixel_uniforms);
    }
    put_u8(out, kEndOfEntries);
  }

  put_size(out, package.builders.size());
  for (const ShaderBuilder& builder : package.builders) {
    put_header(out, builder.header);
    for (const ShaderBuilderEntry& entry : builder.entries) {
      put_entry_index(out, entry.index);
      put_selectors(out, entry.vertex_selectors);
      put_selectors(out, entry.pixel_selectors);
    }
    put_u8(out, kEndOfEntries);
  }

  put_u32(out, package.unknown_before_vertex);
  put_assembled(out, package.vertex_shaders);
  put_u32(out, package.unknown_before_pixel);
  put_assembled(out, package.pixel_shaders);
  put_sized(out, package.name);
  return out;
}

}  // namespace spode::formats
