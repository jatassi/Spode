#pragma once

#include <cstdint>

namespace spode::formats {

// Names for the classes and properties of SPUI objects, to make a dump
// readable. They come from SporeModder FX's description of the game's UI
// classes and are not needed to read or write a file. A class is found by its
// ID; a property by its ID within a class or the classes that class builds on.

// A class in the table, or -1.
int spui_find_class(std::uint32_t class_id);

// The name of a class that spui_find_class() or spui_find_property() gave.
const char* spui_class_name(int class_row);

struct SpuiPropertyName {
  // Null if the class has no property with that ID.
  const char* name = nullptr;
  // For a structure property, the structure's class, in which to look up the
  // properties of its values; otherwise -1.
  int struct_class = -1;
};

// Looks up a property of a class; `class_row` may be -1, which finds nothing.
SpuiPropertyName spui_find_property(int class_row, std::uint32_t property_id);

}  // namespace spode::formats
