#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "spode/formats/prop.hpp"

namespace spode::formats {

// The model of an adventure: what follows the header in the data of a creation
// whose CreationHeader::key.type is kAdventureType (see creation_data.hpp). Unlike the XML model
// of other creations (spore_model.hpp) it is binary, in four parts:
//
//   8 bytes   F9 D4 23 B5 11 00 00 00, the same in every adventure
//   a PROP file (prop.hpp), which does not say how long it is
//   8 bytes   the little-endian numbers 0x11 and the size of what follows
//   a DBPF package (dbpf.hpp)
//
// The layout was worked out from the 69 adventures in the original game's
// packages. Not known: what the first eight bytes and the 0x11 mean, what the
// properties mean (they are IDs without names here), and what the package's
// resource is for; each package there holds one resource.

// The type in the header of an adventure's creation data.
inline constexpr std::uint32_t kAdventureType = 0x366A930D;

struct AdventureModel {
  // The adventure's properties. The game's adventures have 30 to 56, among
  // them one of type PropType::Unknown0.
  PropertyList properties;
  // The DBPF package, as it is. read_dbpf() reads it.
  std::vector<std::uint8_t> package;
  bool operator==(const AdventureModel&) const = default;
};

// Reads an adventure's model. Throws FormatError if it does not have the
// layout above, or the PROP file is one read_prop() would refuse.
AdventureModel read_adventure_model(std::span<const std::uint8_t> data);

// Writes an adventure's model. Throws std::invalid_argument if a property
// cannot be represented (see write_prop()) or the package does not start as a
// DBPF package does, and std::length_error if the package's size does not fit
// 32 bits.
std::vector<std::uint8_t> write_adventure_model(const AdventureModel& model);

}  // namespace spode::formats
