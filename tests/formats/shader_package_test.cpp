#include "spode/formats/shader_package.hpp"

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

// The pieces of a hand-assembled package. Every byte is made up: nothing here comes from the game.
const Bytes kVersion = {0, 0, 0, 7};
const Bytes kNone = {0, 0, 0, 0};
const Bytes kOne = {0, 0, 0, 1};
const Bytes kTwo = {0, 0, 0, 2};
const Bytes kName = {0, 0, 0, 2, 'h', 'i'};
// data_index 0x0102, unknown 0x0304, register_size 0x0506, register_index 0x0708, flags 0x090A0B0C.
const Bytes kUniformA = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
const Bytes kUniformB = {0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B, 0x1C};
// A header: ID, three unknown fields, the two versions, flags. The first has a name and the second has none.
const Bytes kNamedHeader = join({{0xAA, 0xBB, 0xCC, 0xDD}, {0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0, 3},
                                 {0xFF, 0xFE, 3, 0}, {0xFF, 0xFF, 3, 0}, {0, 0, 0, 0x14}, kName});
const Bytes kBareHeader = join({{0, 0, 0, 5}, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
                                {0xFF, 0xFE, 2, 0}, {0xFF, 0xFF, 2, 0x62}, {0, 0, 0, 4}});
// A standard shader with entries 9 and 2, in that order, then one with no entries.
const Bytes kStandardShaders = join({kTwo, kNamedHeader,
                                     {9}, {0, 0, 0, 3, 0xA1, 0xA2, 0xA3}, {0, 0, 0, 1, 0xB1}, kOne, kUniformA, kTwo, kUniformB, kUniformA,
                                     {2}, kNone, kNone, kNone, kNone,
                                     {0xFF}, kBareHeader, {0xFF}});
// A selector: check, three data fields, four flag fields, an unknown byte, the fragment index.
const Bytes kSelector = {7, 0, 1, 0, 2, 0, 3, 0, 0, 0, 0x10, 0, 0, 0, 0x20, 0, 0, 0, 0x30, 0, 0, 0, 0x40, 0xFE, 0x21};
const Bytes kBuilders = join({kOne, kBareHeader, {4}, kOne, kSelector, kNone, {0xFF}});
Bytes fragment_indices(std::uint8_t first, std::uint8_t second) {
  Bytes indices(32, 0);
  indices[0] = first;
  indices[1] = second;
  return indices;
}
// Two uniforms, then their two start registers, then the flags.
const Bytes kVertexShaders = join({{0, 0, 0, 0x77}, kOne, fragment_indices(3, 8), {0, 0, 0, 2, 0xC1, 0xC2},
                                   kTwo, kUniformA, kUniformB, {0, 0, 0, 0x0A}, {0, 0, 0, 0x0B}, {0, 0, 0, 0x99}});
const Bytes kPixelShaders = join({{0, 0, 0, 0x88}, kOne, fragment_indices(1, 0), kNone, kNone, {0, 0, 0, 0x55}});
const Bytes kFile = join({kVersion, kStandardShaders, kBuilders, kVertexShaders, kPixelShaders, kName});
const Bytes kEmptyFile = join({kVersion, kNone, kNone, kNone, kNone, kNone, kNone, kNone});

void test_reads_every_field() {
  const ShaderPackage package = read_shader_package(kFile);
  CHECK(write_shader_package(package) == kFile);
  CHECK(package.name == "hi");

  CHECK(package.standard_shaders.size() == 2);
  if (package.standard_shaders.size() == 2) {
    const StandardShader& shader = package.standard_shaders[0];
    CHECK(shader.header.id == 0xAABBCCDD);
    CHECK((shader.header.unknown == std::array<std::uint32_t, 3>{1, 2, 3}));
    CHECK(shader.header.vertex_shader_version == 0xFFFE0300);
    CHECK(shader.header.pixel_shader_version == 0xFFFF0300);
    CHECK(shader.header.flags == 0x14);
    CHECK(shader.header.name == "hi");
    CHECK(shader.entries.size() == 2);
    if (shader.entries.size() == 2) {
      CHECK(shader.entries[0].index == 9);
      CHECK((shader.entries[0].vertex_bytecode == Bytes{0xA1, 0xA2, 0xA3}));
      CHECK((shader.entries[0].pixel_bytecode == Bytes{0xB1}));
      CHECK((shader.entries[0].vertex_uniforms == std::vector<ShaderUniform>{{0x0102, 0x0304, 0x0506, 0x0708, 0x090A0B0C}}));
      CHECK(shader.entries[0].pixel_uniforms.size() == 2);
      CHECK(shader.entries[0].pixel_uniforms.size() == 2 &&
            (shader.entries[0].pixel_uniforms[0] == ShaderUniform{0x1112, 0x1314, 0x1516, 0x1718, 0x191A1B1C}));
      CHECK(shader.entries[1].index == 2);
      CHECK(shader.entries[1].vertex_bytecode.empty() && shader.entries[1].pixel_uniforms.empty());
    }
    const StandardShader& bare = package.standard_shaders[1];
    CHECK(bare.header.id == 5 && bare.header.flags == 4 && bare.header.name.empty() && bare.entries.empty());
    CHECK(bare.header.pixel_shader_version == 0xFFFF0262);
  }

  CHECK(package.builders.size() == 1);
  if (package.builders.size() == 1 && package.builders[0].entries.size() == 1) {
    const ShaderBuilderEntry& entry = package.builders[0].entries[0];
    CHECK(package.builders[0].header.id == 5);
    CHECK(entry.index == 4);
    CHECK(entry.pixel_selectors.empty());
    CHECK((entry.vertex_selectors == std::vector<FragmentSelector>{{7, {1, 2, 3}, 0x10, 0x20, 0x30, 0x40, 0xFE, 0x21}}));
  } else {
    CHECK(false);
  }

  CHECK(package.unknown_before_vertex == 0x77);
  CHECK(package.unknown_before_pixel == 0x88);
  CHECK(package.vertex_shaders.size() == 1);
  if (package.vertex_shaders.size() == 1) {
    const AssembledShader& shader = package.vertex_shaders[0];
    CHECK(shader.fragment_indices[0] == 3 && shader.fragment_indices[1] == 8 && shader.fragment_indices[31] == 0);
    CHECK((shader.bytecode == Bytes{0xC1, 0xC2}));
    CHECK(shader.data_flags == 0x99);
    CHECK(shader.uniforms.size() == 2);
    if (shader.uniforms.size() == 2) {
      CHECK(shader.uniforms[0].uniform.data_index == 0x0102 && shader.uniforms[0].start_register == 0x0A);
      CHECK(shader.uniforms[1].uniform.data_index == 0x1112 && shader.uniforms[1].start_register == 0x0B);
    }
  }
  CHECK(package.pixel_shaders.size() == 1);
  CHECK(package.pixel_shaders.size() == 1 && package.pixel_shaders[0].fragment_indices[0] == 1 &&
        package.pixel_shaders[0].bytecode.empty() && package.pixel_shaders[0].data_flags == 0x55);
}

void test_empty_package() {
  const ShaderPackage package = read_shader_package(kEmptyFile);
  CHECK(package == ShaderPackage{});
  CHECK(write_shader_package(ShaderPackage{}) == kEmptyFile);
}

void test_rejects_malformed_files() {
  // Every proper prefix of the file is a truncated file.
  for (std::size_t size = 0; size < kFile.size(); ++size) {
    CHECK_THROWS(read_shader_package(Bytes(kFile.begin(), kFile.begin() + static_cast<std::ptrdiff_t>(size))), FormatError);
  }
  CHECK_THROWS(read_shader_package(join({kFile, {0}})), FormatError);
  for (const std::uint8_t version : {6, 8}) {
    Bytes other = kEmptyFile;
    other[3] = version;
    CHECK_THROWS(read_shader_package(other), FormatError);
  }
  // A count far beyond what the file holds is refused before anything is allocated for it.
  Bytes huge = kEmptyFile;
  huge[4] = 0xFF;
  CHECK_THROWS(read_shader_package(huge), FormatError);
}

void test_writer_refuses_what_it_cannot_represent() {
  ShaderPackage named;
  named.standard_shaders.emplace_back().header.name = "x";  // without kShaderHasName
  CHECK_THROWS(write_shader_package(named), std::invalid_argument);
  named.standard_shaders[0].header.flags = kShaderHasName;
  CHECK(read_shader_package(write_shader_package(named)) == named);

  ShaderPackage standard;
  standard.standard_shaders.emplace_back().entries.emplace_back().index = 0xFF;
  CHECK_THROWS(write_shader_package(standard), std::invalid_argument);
  ShaderPackage builder;
  builder.builders.emplace_back().entries.emplace_back().index = 0xFF;
  CHECK_THROWS(write_shader_package(builder), std::invalid_argument);
  builder.builders[0].entries[0].index = 0xFE;
  CHECK(read_shader_package(write_shader_package(builder)) == builder);
}

}  // namespace

int main() {
  test_reads_every_field();
  test_empty_package();
  test_rejects_malformed_files();
  test_writer_refuses_what_it_cannot_represent();
  return check_result();
}
