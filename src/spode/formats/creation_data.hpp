#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "spode/formats/dbpf.hpp"

namespace spode::formats {

// The data a creation PNG carries (Creation::data) is a header of text
// fields, then the model: XML for most creations, a binary format for
// adventures. The header is "spore", then fixed-width lowercase hexadecimal
// numbers and length-prefixed strings with nothing between them.
//
// The field order follows the public decoder by ymgve and rick (2008), and
// every creation in the original game's packages parses with it. What a field
// means is confirmed only where noted; the other names are that decoder's
// labels.

struct CreationHeader {
  // 5 or 6. Version 6 adds `parent_id`.
  std::uint32_t version = 5;
  // The creation's resource key. In the game's packages the instance and the
  // group equal those of the PNG resource itself.
  ResourceKey key;
  std::uint32_t machine_id = 0;
  // All ones in the game's packages, except in adventures.
  std::uint64_t asset_id = ~std::uint64_t{0};
  // Present exactly when the version is 6.
  std::optional<std::uint64_t> parent_id;
  std::uint64_t time = 0;
  std::string author;
  std::uint64_t author_id = 0;
  std::string name;
  std::string description;
  std::string tags;
  bool operator==(const CreationHeader&) const = default;
};

struct CreationData {
  CreationHeader header;
  // Everything after the header, as it is.
  std::vector<std::uint8_t> model;
  bool operator==(const CreationData&) const = default;
};

// Reads creation data. It accepts only what write_creation_data() reproduces
// byte for byte and what the game's files give evidence for, and throws
// FormatError otherwise. Beside malformed headers, that excludes two things no
// file in the game's packages has: strings with bytes outside ASCII (whether
// a length then counts bytes or characters is not known), and a non-zero
// count in the header's last field (the 2008 decoder reads that many
// eight-digit numbers after it).
CreationData read_creation_data(std::span<const std::uint8_t> data);

// Writes creation data. Throws std::invalid_argument if the header cannot be
// represented: a version other than 5 or 6, a parent ID that does not go with
// the version, or a string that is not ASCII or is too long for its length
// field (255 bytes for the author, name and tags, 4095 for the description).
std::vector<std::uint8_t> write_creation_data(const CreationData& data);

}  // namespace spode::formats
