#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace spode::formats {

// A PROP file is a list of properties: each has a 32-bit ID (the hash of its
// name), a type, and one value or an array of values. Spore keeps most of its
// game data in these. The layout follows SporeModder FX's reader and was
// checked against every PROP resource in the original game's packages.
//
// Counts, IDs and plain numbers are big-endian; keys, texts, vectors,
// transforms and boxes are little-endian.

// The DBPF resource type of a PROP file.
inline constexpr std::uint32_t kPropResourceType = 0x00B1B104;

// The types that occur in the game's files. SporeModder FX lists more (8, 16
// and 64-bit integers, double, characters), which no file there uses; the
// reader rejects those rather than guess at them.
enum class PropType : std::uint16_t {
  // Not in SporeModder FX's list, and its meaning is not known. No PROP
  // resource in the game's packages has it, but the model of every adventure
  // there has one such property (ID 0x040539D4): a single value that fills a
  // 16-byte slot with what looks like leftover memory. Only that form is read,
  // and the 16 bytes are kept as they are.
  Unknown0 = 0x00,
  Bool = 0x01,
  Int32 = 0x09,
  UInt32 = 0x0A,
  Float = 0x0D,
  String8 = 0x12,
  String16 = 0x13,
  Key = 0x20,
  Text = 0x22,
  Vector2 = 0x30,
  Vector3 = 0x31,
  ColorRgb = 0x32,
  Vector4 = 0x33,
  ColorRgba = 0x34,
  Transform = 0x38,
  BBox = 0x39,
};

// A reference to a resource, in the order the file stores the three IDs.
struct PropKey {
  std::uint32_t instance = 0;
  std::uint32_t type = 0;
  std::uint32_t group = 0;
  bool operator==(const PropKey&) const = default;
};

// A localized string: where to look it up, and the text to fall back on. The
// file gives the text a fixed 256 UTF-16 units, so it holds at most 255.
struct PropText {
  std::uint32_t table = 0;
  std::uint32_t instance = 0;
  std::u16string text;
  bool operator==(const PropText&) const = default;
};

struct PropTransform {
  // Two 16-bit fields that SporeModder FX calls "flags" and "transformCount".
  // The game's files hold the pairs (6, 3), (4, 1) and (4, 2).
  std::uint16_t flags = 0;
  std::uint16_t count = 0;
  std::array<float, 3> offset{};
  float scale = 0;
  // A 3x3 matrix, in file order.
  std::array<float, 9> rotation{};
  bool operator==(const PropTransform&) const = default;
};

struct PropBBox {
  std::array<float, 3> min{};
  std::array<float, 3> max{};
  bool operator==(const PropBBox&) const = default;
};

// A property's values, one alternative per representation: Vector3 and
// ColorRgb share one, as do Vector4 and ColorRgba. The last is Unknown0's.
using PropValues =
    std::variant<std::vector<bool>, std::vector<std::int32_t>, std::vector<std::uint32_t>, std::vector<float>,
                 std::vector<std::string>, std::vector<std::u16string>, std::vector<PropKey>, std::vector<PropText>,
                 std::vector<std::array<float, 2>>, std::vector<std::array<float, 3>>,
                 std::vector<std::array<float, 4>>, std::vector<PropTransform>, std::vector<PropBBox>,
                 std::vector<std::array<std::uint8_t, 16>>>;

// Flag bits that say how a property's values are stored.
inline constexpr std::uint16_t kPropArrayMask = 0x0030;

struct Property {
  std::uint32_t id = 0;
  PropType type = PropType::Bool;
  // Kept as read. If no kPropArrayMask bit is set the property holds exactly
  // one value; otherwise it is an array. The other bits' meaning is unknown:
  // the game's files use 0x0000 and 0x000D for single values, and 0x001C and
  // 0x009C for arrays.
  std::uint16_t flags = 0;
  PropValues values;
  // A single Key, Vector2, Vector3 or ColorRgb fills a 16-byte slot, and these
  // are the slot's bytes after the value (4, 8, 4 and 4 of them). The game's
  // files have leftover memory there, so they are kept to write the file back
  // as it was. Empty for every other property.
  std::vector<std::uint8_t> padding;

  bool is_array() const { return (flags & kPropArrayMask) != 0; }
  bool operator==(const Property&) const = default;
};

struct PropertyList {
  // In file order, which in the game's files is ascending by ID.
  std::vector<Property> properties;
  bool operator==(const PropertyList&) const = default;
};

// Reads a PROP file. It accepts only what write_prop() reproduces byte for
// byte, and throws FormatError for anything else: a type outside PropType, a
// truncated file, bytes after the last property, a boolean that is not 0 or 1,
// a text with anything but zeros after its terminator, or an array of
// Unknown0.
PropertyList read_prop(std::span<const std::uint8_t> file);

// Reads a PROP file that other data follows, as in an adventure's model. Sets
// `size` to the number of bytes the file takes at the start of `data`: a PROP
// file does not say how long it is, so its end is found by reading it.
PropertyList read_prop_prefix(std::span<const std::uint8_t> data, std::size_t& size);

// Writes a PROP file. Throws std::invalid_argument if a property cannot be
// represented: values of the wrong kind for its type, a single-value property
// without exactly one value, padding of the wrong size, a text that is too
// long or contains a zero unit, or an array of Unknown0.
std::vector<std::uint8_t> write_prop(const PropertyList& list);

}  // namespace spode::formats
