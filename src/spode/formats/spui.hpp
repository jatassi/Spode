#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace spode::formats {

// An SPUI file is the layout of one of the game's screens: the images it uses,
// then a list of objects (windows, buttons, drawables, layout rules, effects),
// each with a class ID and a list of properties. Objects refer to each other
// and to the images by index, which is what makes the list a tree of windows.
// The layout follows SporeModder FX's reader and was checked against every
// SPUI resource in the original game's packages. Everything is little-endian.

// The DBPF resource type of an SPUI file.
inline constexpr std::uint32_t kSpuiResourceType = 0x250FE9A2;

// The only version the game's files have. Older versions store hit masks
// differently; the reader rejects them.
inline constexpr std::uint16_t kSpuiVersion = 3;

// A reference to an image resource, in the order the file stores the three IDs.
struct SpuiKey {
  std::uint32_t instance = 0;
  std::uint32_t type = 0;
  std::uint32_t group = 0;
  bool operator==(const SpuiKey&) const = default;
};

// The shape of a window that is not a rectangle, as run lengths. What the runs
// count is not interpreted here; they are kept as read.
struct SpuiHitMask {
  std::uint32_t width = 0;
  std::uint32_t height = 0;
  std::vector<std::uint16_t> runs;
  bool operator==(const SpuiHitMask&) const = default;
};

// A text: either the text itself, or where to look it up.
struct SpuiText {
  bool localized = false;
  // Used if localized.
  std::uint32_t table = 0;
  std::uint32_t instance = 0;
  // Used if not localized. At most 32,767 UTF-16 units.
  std::u16string text;
  bool operator==(const SpuiText&) const = default;
};

// A reference to something else in the file. The indexes count through the
// images, then the atlases, then the hit masks, then the objects; -1 refers to
// nothing. See SpuiFile::object_index().
struct SpuiReference {
  std::int16_t index = -1;
  bool operator==(const SpuiReference&) const = default;
};

struct SpuiProperty;

// One value of a structure property: a list of properties of its own.
struct SpuiStruct {
  std::vector<SpuiProperty> properties;
  bool operator==(const SpuiStruct&) const;
};

struct SpuiStructs {
  // A 32-bit field that SporeModder FX reads as "unknown" and writes as zero.
  // The game's files hold ten different values there, the same for every use
  // of one kind of structure. Kept as read.
  std::uint32_t unknown = 0;
  std::vector<SpuiStruct> items;
  bool operator==(const SpuiStructs&) const = default;
};

// The type codes that occur in the game's files. SporeModder FX lists more
// (16 and 64-bit integers, double), which no file there uses; the reader
// rejects those rather than guess at them.
enum class SpuiType : std::uint16_t {
  Bool = 2,
  Int8 = 3,
  Int32 = 5,
  UInt8 = 7,
  UInt32 = 9,
  Float = 11,
  Point = 15,   // two 32-bit integers
  Rect = 16,    // four floats
  Vector2 = 17, // two floats
  Text = 18,
  Reference = 19,
  Struct = 20,
};

// A property's values, one alternative per type, in the order of SpuiType.
using SpuiValues =
    std::variant<std::vector<bool>, std::vector<std::int8_t>, std::vector<std::int32_t>, std::vector<std::uint8_t>,
                 std::vector<std::uint32_t>, std::vector<float>, std::vector<std::array<std::int32_t, 2>>,
                 std::vector<std::array<float, 4>>, std::vector<std::array<float, 2>>, std::vector<SpuiText>,
                 std::vector<SpuiReference>, SpuiStructs>;

struct SpuiProperty {
  std::uint32_t id = 0;
  // Every property is stored as a count and that many values, at most 65,535.
  SpuiValues values;

  SpuiType type() const;
  bool operator==(const SpuiProperty&) const = default;
};

inline bool SpuiStruct::operator==(const SpuiStruct& other) const { return properties == other.properties; }

struct SpuiObject {
  // Says what the object is: a window, a button, a drawable and so on.
  std::uint32_t class_id = 0;
  // Set on the objects a screen starts from; the others are reached from them.
  bool root = false;
  // In file order. At most 32,767.
  std::vector<SpuiProperty> properties;
  bool operator==(const SpuiObject&) const = default;
};

struct SpuiFile {
  std::vector<SpuiKey> images;
  // Images that hold several pictures; an object of the atlas class picks one.
  std::vector<SpuiKey> atlases;
  std::vector<SpuiHitMask> hit_masks;
  std::vector<SpuiObject> objects;

  // The position in `objects` that a reference points at, or -1 if it points
  // at nothing, an image, an atlas or a hit mask, or outside the file.
  std::ptrdiff_t object_index(SpuiReference reference) const;
  bool operator==(const SpuiFile&) const = default;
};

// Reads an SPUI file. It accepts only what write_spui() reproduces byte for
// byte, and throws FormatError for anything else: a version other than 3, a
// type outside SpuiType, a truncated file, bytes after the end mark, a boolean
// that is not 0 or 1, a hit mask stored as a reference to a file, or objects
// whose properties are not given once each in the objects' order. References
// are not checked: one may point outside the file.
SpuiFile read_spui(std::span<const std::uint8_t> file);

// Writes an SPUI file. Throws std::invalid_argument if a count does not fit
// its field: more than 65,535 images, atlases, hit masks, objects or values of
// a property, or more than 32,767 properties in an object or units in a text.
std::vector<std::uint8_t> write_spui(const SpuiFile& file);

}  // namespace spode::formats
