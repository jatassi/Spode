#include "spode/formats/shader_fragments.hpp"

#include <stdexcept>

#include "spode/formats/smt_bytes.hpp"

namespace spode::formats {
namespace {

using smt::Bytes;
using smt::put_sized;
using smt::put_size;
using smt::put_u32;
using smt::put_u8;
using smt::Reader;

// The fields from the flags to the uniforms, which both kinds of fragment hold alike.
void get_code(Reader& in, FragmentCode& f) {
  f.flags = in.u32();
  f.main_code = in.string();
  f.declare_code = in.string();
  f.uniforms.resize(in.count(4 + smt::kUniformSize));
  for (FragmentUniform& u : f.uniforms) {
    u.declaration = in.string();
    u.uniform = smt::get_uniform(in);
  }
}
void put_code(Bytes& out, const FragmentCode& f) {
  if ((f.flags & kFragmentHasName) == 0 && !f.name.empty()) {
    throw std::invalid_argument("shader fragments: a fragment has a name but not the flag for one");
  }
  put_u32(out, f.flags);
  put_sized(out, f.main_code);
  put_sized(out, f.declare_code);
  put_size(out, f.uniforms.size());
  for (const FragmentUniform& u : f.uniforms) {
    put_sized(out, u.declaration);
    smt::put_uniform(out, u.uniform);
  }
}
void get_name(Reader& in, FragmentCode& f) {
  if ((f.flags & kFragmentHasName) != 0) f.name = in.string();
}
void put_name(Bytes& out, const FragmentCode& f) {
  if ((f.flags & kFragmentHasName) != 0) put_sized(out, f.name);
}

}  // namespace

ShaderFragments read_shader_fragments(std::span<const std::uint8_t> file) {
  Reader in(file, "shader fragments");
  if (in.u32() != kShaderFragmentsVersion) in.fail("only version 1 is supported");
  ShaderFragments fragments;
  fragments.vertex_fragments.resize(kVertexFragmentCount);
  for (VertexFragment& f : fragments.vertex_fragments) {
    f.input = in.u32();
    f.output = in.u32();
    f.output_texcoord_count = in.u8();
    f.texcoord_size = in.u8();
    f.register_count = in.u8();
    get_code(in, f);
    get_name(in, f);
  }
  fragments.pixel_fragments.resize(kPixelFragmentCount);
  for (PixelFragment& f : fragments.pixel_fragments) {
    f.input = in.u32();
    f.output = in.u32();
    f.sampler_count = in.u8();
    f.register_count = in.u8();
    get_code(in, f);
    f.texture_instance = in.u32();
    f.texture_group = in.u32();
    f.min_filter = in.u32();
    f.mag_filter = in.u32();
    f.mip_filter = in.u32();
    f.texture_address_count = in.u32();
    for (std::uint32_t& address : f.texture_addresses) address = in.u32();
    get_name(in, f);
  }
  in.expect_end();
  return fragments;
}

std::vector<std::uint8_t> write_shader_fragments(const ShaderFragments& fragments) {
  if (fragments.vertex_fragments.size() != kVertexFragmentCount || fragments.pixel_fragments.size() != kPixelFragmentCount) {
    throw std::invalid_argument("shader fragments: a file holds 255 vertex and 256 pixel fragments");
  }
  Bytes out;
  put_u32(out, kShaderFragmentsVersion);
  for (const VertexFragment& f : fragments.vertex_fragments) {
    put_u32(out, f.input);
    put_u32(out, f.output);
    put_u8(out, f.output_texcoord_count);
    put_u8(out, f.texcoord_size);
    put_u8(out, f.register_count);
    put_code(out, f);
    put_name(out, f);
  }
  for (const PixelFragment& f : fragments.pixel_fragments) {
    put_u32(out, f.input);
    put_u32(out, f.output);
    put_u8(out, f.sampler_count);
    put_u8(out, f.register_count);
    put_code(out, f);
    put_u32(out, f.texture_instance);
    put_u32(out, f.texture_group);
    put_u32(out, f.min_filter);
    put_u32(out, f.mag_filter);
    put_u32(out, f.mip_filter);
    put_u32(out, f.texture_address_count);
    for (const std::uint32_t address : f.texture_addresses) put_u32(out, address);
    put_name(out, f);
  }
  return out;
}

}  // namespace spode::formats
