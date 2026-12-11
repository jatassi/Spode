#include "spode/assets/part.hpp"

#include <charconv>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

#include "spode/formats/name_hash.hpp"
#include "spode/formats/prop.hpp"

namespace spode::assets {
namespace {

std::string hex(std::uint32_t value) {
  char text[11];
  std::snprintf(text, sizeof text, "0x%08x", static_cast<unsigned>(value));
  return text;
}

// The value of "0x" followed by one to eight hexadecimal digits, or nothing.
std::optional<std::uint32_t> parse_id(std::string_view text) {
  if (text.size() < 3 || text.size() > 10 || text[0] != '0' || (text[1] != 'x' && text[1] != 'X')) return std::nullopt;
  std::uint32_t value = 0;
  const auto result = std::from_chars(text.data() + 2, text.data() + text.size(), value, 16);
  if (result.ec != std::errc() || result.ptr != text.data() + text.size()) return std::nullopt;
  return value;
}

// The resource a property names, if the list has the property as a single key.
std::optional<formats::ResourceKey> key_property(const formats::PropertyList& list, std::uint32_t id) {
  for (const formats::Property& property : list.properties) {
    if (property.id != id || property.type != formats::PropType::Key || property.is_array()) continue;
    const formats::PropKey& key = std::get<std::vector<formats::PropKey>>(property.values).front();
    return formats::ResourceKey{key.type, key.group, key.instance};
  }
  return std::nullopt;
}

}  // namespace

Part find_part(const Packages& packages, std::string_view name) {
  std::optional<std::uint32_t> wanted_group;
  std::string_view part_name = name;
  if (const std::size_t mark = name.find('!'); mark != std::string_view::npos) {
    wanted_group = parse_id(name.substr(0, mark));
    if (!wanted_group) throw std::runtime_error("the group before \"!\" must be an ID such as 0x40626000");
    part_name = name.substr(mark + 1);
  }
  if (part_name.empty()) throw std::runtime_error("the part's name is empty");
  const std::uint32_t instance = parse_id(part_name).value_or(formats::hash_name(part_name));

  // Every property file with the name's ID that names a model.
  std::vector<Part> found;
  for (const std::uint32_t group : packages.groups_of(formats::kPropResourceType, instance)) {
    if (wanted_group && group != *wanted_group) continue;
    const Packages::Resource resource = *packages.find({formats::kPropResourceType, group, instance});
    const formats::PropertyList list = formats::read_prop(resource.bytes);
    const std::optional<formats::ResourceKey> model = key_property(list, kPropModelMeshLod0);
    if (!model) continue;
    found.push_back({resource.key, resource.package, *model, key_property(list, kPropSkinpaintDiffuseTexture)});
  }
  if (found.empty()) {
    throw std::runtime_error("no part is named " + std::string(name) + " (no property file with instance ID " + hex(instance) +
                             " names a model)");
  }
  if (found.size() > 1) {
    std::string message = "several parts are named " + std::string(name) + "; put one of these groups and \"!\" before the name:";
    for (const Part& part : found) message += " " + hex(part.properties.group);
    throw std::runtime_error(message);
  }
  return found.front();
}

}  // namespace spode::assets
