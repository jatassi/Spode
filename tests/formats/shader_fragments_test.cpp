#include "spode/formats/shader_fragments.hpp"

#include <cstdint>
#include <initializer_list>
#include <stdexcept>
#include <vector>

#include "check.hpp"
#include "spode/formats/format_error.hpp"

using namespace spode::formats;
using Bytes = std::vector<std::uint8_t>;

namespace {

Bytes join(std::initializer_list<Bytes> parts) {
  Bytes out;
  for (const Bytes& part : parts) out.insert(out.end(), part.begin(), part.end());
  return out;
}
Bytes repeat(const Bytes& part, std::size_t times) {
  Bytes out;
  for (std::size_t i = 0; i < times; ++i) out.insert(out.end(), part.begin(), part.end());
  return out;
}

// Every byte is made up: nothing here comes from the game.
const Bytes kVersion = {0, 0, 0, 1};
const Bytes kNone = {0, 0, 0, 0};
// A slot not in use: zeros throughout, so no name. 27 bytes for a vertex fragment and 62 for a pixel fragment.
const Bytes kEmptyVertex(27, 0);
const Bytes kEmptyPixel(62, 0);
// A uniform: its declaration, then data_index 0x0102, unknown 0x0304, register_size 0x0506,
// register_index 0x0708, flags 0x090A0B0C.
const Bytes kUniform = {0, 0, 0, 3, 'f', ' ', 'x', 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
// Input, output, texcoord count and size, register count, flags (defined and named), main code,
// declare code, one uniform, name.
const Bytes kVertex = join({{0, 0, 0, 0x21}, {0, 0, 0, 0x22}, {0x23, 0x24, 0x25}, {0, 0, 0, 3},
                            {0, 0, 0, 2, 'm', ';'}, {0, 0, 0, 1, 'd'}, {0, 0, 0, 1}, kUniform, {0, 0, 0, 2, 'v', 'f'}});
// Input, output, sampler count, register count, flags (defined, no name), main code, declare code,
// no uniforms, texture instance and group, three filters, address count, three addresses.
const Bytes kPixel = join({{0, 0, 0, 0x31}, {0, 0, 0, 0x32}, {0x33, 0x34}, {0, 0, 0, 1}, {0, 0, 0, 1, 'p'}, kNone, kNone,
                           {0, 0, 0, 0x41}, {0, 0, 0, 0x42}, {0, 0, 0, 0x43}, {0, 0, 0, 0x44}, {0, 0, 0, 0x45},
                           {0, 0, 0, 0x46}, {0, 0, 0, 0x47, 0, 0, 0, 0x48, 0xCD, 0xCD, 0xCD, 0xCD}});
// The vertex fragment in slot 1 and the pixel fragment in the last slot.
const Bytes kFile = join({kVersion, kEmptyVertex, kVertex, repeat(kEmptyVertex, 253), repeat(kEmptyPixel, 255), kPixel});

void test_reads_every_field() {
  const ShaderFragments fragments = read_shader_fragments(kFile);
  CHECK(write_shader_fragments(fragments) == kFile);
  CHECK(fragments.vertex_fragments.size() == 255);
  CHECK(fragments.pixel_fragments.size() == 256);
  if (fragments.vertex_fragments.size() != 255 || fragments.pixel_fragments.size() != 256) return;

  CHECK(fragments.vertex_fragments[0] == VertexFragment{});
  CHECK(fragments.vertex_fragments[254] == VertexFragment{});
  const VertexFragment& v = fragments.vertex_fragments[1];
  CHECK(v.input == 0x21 && v.output == 0x22);
  CHECK(v.output_texcoord_count == 0x23 && v.texcoord_size == 0x24 && v.register_count == 0x25);
  CHECK(v.flags == (kFragmentDefined | kFragmentHasName));
  CHECK(v.main_code == "m;" && v.declare_code == "d" && v.name == "vf");
  CHECK((v.uniforms == std::vector<FragmentUniform>{{"f x", {0x0102, 0x0304, 0x0506, 0x0708, 0x090A0B0C}}}));

  CHECK(fragments.pixel_fragments[0] == PixelFragment{});
  const PixelFragment& p = fragments.pixel_fragments[255];
  CHECK(p.input == 0x31 && p.output == 0x32 && p.sampler_count == 0x33 && p.register_count == 0x34);
  CHECK(p.flags == kFragmentDefined && p.main_code == "p" && p.declare_code.empty() && p.uniforms.empty() && p.name.empty());
  CHECK(p.texture_instance == 0x41 && p.texture_group == 0x42);
  CHECK(p.min_filter == 0x43 && p.mag_filter == 0x44 && p.mip_filter == 0x45 && p.texture_address_count == 0x46);
  CHECK((p.texture_addresses == std::array<std::uint32_t, 3>{0x47, 0x48, 0xCDCDCDCD}));
}

void test_rejects_malformed_files() {
  // Cut inside each part of the two fragments in use, and at the very end.
  const std::size_t vertex_at = kVersion.size() + kEmptyVertex.size();
  for (std::size_t i = 0; i < kVertex.size(); ++i) {
    CHECK_THROWS(read_shader_fragments(Bytes(kFile.begin(), kFile.begin() + static_cast<std::ptrdiff_t>(vertex_at + i))), FormatError);
  }
  for (std::size_t i = 1; i <= kPixel.size(); ++i) {
    CHECK_THROWS(read_shader_fragments(Bytes(kFile.begin(), kFile.end() - static_cast<std::ptrdiff_t>(i))), FormatError);
  }
  CHECK_THROWS(read_shader_fragments(Bytes{}), FormatError);
  CHECK_THROWS(read_shader_fragments(join({kFile, {0}})), FormatError);
  // A 256th vertex fragment's worth of bytes too few, as in a file with 255 pixel fragments.
  CHECK_THROWS(read_shader_fragments(join({kVersion, repeat(kEmptyVertex, 255), repeat(kEmptyPixel, 255)})), FormatError);
  for (const std::uint8_t version : {0, 2}) {
    Bytes other = kFile;
    other[3] = version;
    CHECK_THROWS(read_shader_fragments(other), FormatError);
  }
  // A uniform count far beyond what the file holds.
  Bytes huge = join({kVersion, kEmptyVertex, repeat(kEmptyVertex, 254), repeat(kEmptyPixel, 256)});
  CHECK(read_shader_fragments(huge).vertex_fragments.size() == 255);
  huge[kVersion.size() + 23] = 0xFF;
  CHECK_THROWS(read_shader_fragments(huge), FormatError);
}

void test_writer_refuses_what_it_cannot_represent() {
  ShaderFragments fragments = read_shader_fragments(kFile);
  fragments.pixel_fragments[3].name = "x";  // without kFragmentHasName
  CHECK_THROWS(write_shader_fragments(fragments), std::invalid_argument);
  fragments.pixel_fragments[3].flags = kFragmentHasName;
  CHECK(read_shader_fragments(write_shader_fragments(fragments)) == fragments);
  fragments.vertex_fragments[7].name = "y";
  CHECK_THROWS(write_shader_fragments(fragments), std::invalid_argument);
  fragments.vertex_fragments[7].name.clear();

  fragments.vertex_fragments.pop_back();
  CHECK_THROWS(write_shader_fragments(fragments), std::invalid_argument);
  fragments.vertex_fragments.emplace_back();
  fragments.pixel_fragments.emplace_back();
  CHECK_THROWS(write_shader_fragments(fragments), std::invalid_argument);
  CHECK_THROWS(write_shader_fragments(ShaderFragments{}), std::invalid_argument);
}

}  // namespace

int main() {
  test_reads_every_field();
  test_rejects_malformed_files();
  test_writer_refuses_what_it_cannot_represent();
  return check_result();
}
