#pragma once

#include <string>

#include "spode/formats/spui.hpp"

namespace spode::formats {

// Describes an SPUI file as indented text, for people to read: the images,
// atlases and hit masks, then the objects as a tree. Each root object is
// followed by its properties, and an object that a property refers to is
// written out beneath that property the first time it is reached; later
// references name it by number. Objects that no root reaches, or that sit
// more than 100 objects deep, come last.
// Classes and properties are shown by the names in spui_names.hpp, or by ID
// where that has none. Text comes out as UTF-8.
std::string dump_spui(const SpuiFile& file);

}  // namespace spode::formats
