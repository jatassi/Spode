#include "spode/formats/material_links.hpp"

#include <stdexcept>

#include "spode/formats/smt_bytes.hpp"

namespace spode::formats {
namespace {
constexpr std::uint32_t kEndOfMaterials = 0xFFFFFFFF;
}

MaterialLinks read_material_links(std::span<const std::uint8_t> file) {
  smt::Reader in(file, "material links");
  if (in.u32() != kMaterialLinksVersion) in.fail("only version 0 is supported");
  MaterialLinks links;
  for (std::uint32_t id = in.u32(); id != kEndOfMaterials; id = in.u32()) {
    MaterialLink& material = links.materials.emplace_back();
    material.id = id;
    material.state_count = in.u8();
    material.textures.resize(in.u8());
    for (MaterialTexture& texture : material.textures) {
      texture.instance = in.u32();
      texture.group = in.u32();
    }
  }
  in.expect_end();
  return links;
}

std::vector<std::uint8_t> write_material_links(const MaterialLinks& links) {
  smt::Bytes out;
  smt::put_u32(out, kMaterialLinksVersion);
  for (const MaterialLink& material : links.materials) {
    if (material.id == kEndOfMaterials) throw std::invalid_argument("material links: a material's ID is 0xFFFFFFFF");
    if (material.textures.size() > 0xFF) throw std::invalid_argument("material links: a material has over 255 textures");
    smt::put_u32(out, material.id);
    smt::put_u8(out, material.state_count);
    smt::put_u8(out, static_cast<std::uint8_t>(material.textures.size()));
    for (const MaterialTexture& texture : material.textures) {
      smt::put_u32(out, texture.instance);
      smt::put_u32(out, texture.group);
    }
  }
  smt::put_u32(out, kEndOfMaterials);
  return out;
}

}  // namespace spode::formats
