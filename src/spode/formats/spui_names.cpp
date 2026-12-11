#include "spode/formats/spui_names.hpp"

#include <cstddef>
#include <iterator>

namespace spode::formats {
namespace {

struct ClassRow {
  std::uint32_t id;
  bool abstract;
  const char* name;
  int base;
};

struct PropertyRow {
  int class_row;
  std::uint32_t id;
  const char* name;
  int struct_class;
};

#include "spode/formats/spui_names.inc"

}  // namespace

int spui_find_class(std::uint32_t class_id) {
  // A base class can share its ID with the class that objects really have, and
  // two classes share an ID in places; SporeModder FX takes the last one that
  // is not abstract.
  for (int row = static_cast<int>(std::size(kClasses)); row-- > 0;) {
    if (kClasses[row].id == class_id && !kClasses[row].abstract && class_id != 0) return row;
  }
  return -1;
}

const char* spui_class_name(int class_row) { return kClasses[class_row].name; }

SpuiPropertyName spui_find_property(int class_row, std::uint32_t property_id) {
  for (; class_row >= 0; class_row = kClasses[class_row].base) {
    // A class can list an ID twice, an old use of it and the present one;
    // SporeModder FX takes the last.
    for (std::size_t row = std::size(kProperties); row-- > 0;) {
      const PropertyRow& property = kProperties[row];
      if (property.class_row == class_row && property.id == property_id) return {property.name, property.struct_class};
    }
  }
  return {};
}

}  // namespace spode::formats
