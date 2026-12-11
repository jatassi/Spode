#include "spode/formats/material_links.hpp"

#include <cstdint>
#include <stdexcept>
#include <vector>

#include "check.hpp"
#include "spode/formats/format_error.hpp"

using namespace spode::formats;
using Bytes = std::vector<std::uint8_t>;

namespace {

// Version 0; a material with 2 states and 2 textures; one with 1 state and no textures; the end.
// Every byte is made up: nothing here comes from the game.
const Bytes kFile = {0,    0,    0,    0,                                            //
                     0x11, 0x22, 0x33, 0x44, 2, 2,                                   //
                     0,    0,    0,    0xA1, 0, 0, 0, 0xA2, 0, 0, 0, 0xB1, 0, 0, 0, 0xB2,  //
                     0,    0,    0,    5,    1, 0,                                   //
                     0xFF, 0xFF, 0xFF, 0xFF};

void test_reads_every_field() {
  const MaterialLinks links = read_material_links(kFile);
  CHECK(write_material_links(links) == kFile);
  const MaterialLinks expected{{{0x11223344, 2, {{0xA1, 0xA2}, {0xB1, 0xB2}}}, {5, 1, {}}}};
  CHECK(links == expected);

  const Bytes empty = {0, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF};
  CHECK(read_material_links(empty) == MaterialLinks{});
  CHECK(write_material_links(MaterialLinks{}) == empty);
}

void test_rejects_malformed_files() {
  for (std::size_t size = 0; size < kFile.size(); ++size) {
    CHECK_THROWS(read_material_links(Bytes(kFile.begin(), kFile.begin() + static_cast<std::ptrdiff_t>(size))), FormatError);
  }
  Bytes trailing = kFile;
  trailing.push_back(0);
  CHECK_THROWS(read_material_links(trailing), FormatError);
  Bytes version_1 = kFile;
  version_1[3] = 1;
  CHECK_THROWS(read_material_links(version_1), FormatError);
}

void test_writer_refuses_what_it_cannot_represent() {
  MaterialLinks links;
  links.materials.push_back({0xFFFFFFFF, 0, {}});
  CHECK_THROWS(write_material_links(links), std::invalid_argument);
  links.materials[0].id = 0xFFFFFFFE;
  links.materials[0].textures.resize(255);
  CHECK(read_material_links(write_material_links(links)) == links);
  links.materials[0].textures.resize(256);
  CHECK_THROWS(write_material_links(links), std::invalid_argument);
}

}  // namespace

int main() {
  test_reads_every_field();
  test_rejects_malformed_files();
  test_writer_refuses_what_it_cannot_represent();
  return check_result();
}
