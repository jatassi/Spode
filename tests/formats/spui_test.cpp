#include "spode/formats/spui.hpp"

#include <array>
#include <cstdint>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <vector>

#include "check.hpp"
#include "spode/formats/format_error.hpp"

using namespace spode::formats;
using Bytes = std::vector<std::uint8_t>;

namespace {

Bytes join(std::initializer_list<Bytes> parts) {
  Bytes out;
  for (const Bytes& part : parts) out.insert(out.end(), part.begin(), part.end());
  return out;
}

const Bytes kMagic = {0xB8, 0x3F, 0xFE, 0xE3};
const Bytes kVersion = {3, 0};
const Bytes kEnd = {0xF5, 0x5F, 0xFF, 0xFF, 0x47, 0xC0, 0x01, 0x1C};
const Bytes kOneFloat = {0x00, 0x00, 0x80, 0x3F};  // 1.0
const Bytes kTwoFloat = {0x00, 0x00, 0x00, 0x40};  // 2.0

// A file with nothing but one object of class 0x11223344, whose block is
// `block`: the property count and the properties.
Bytes one_object(const Bytes& block) {
  return join({kMagic, kVersion, {0, 0, 0, 0, 0, 0, 1, 0}, {0x44, 0x33, 0x22, 0x11}, {0xF5, 0x5F, 0, 0}, block, kEnd});
}

// A file whose one object has one property with ID 0x0A0B0C0D: `rest` is the type, the count and the values.
Bytes one_property(const Bytes& rest) { return one_object(join({{1, 0, 0x0D, 0x0C, 0x0B, 0x0A}, rest})); }

// Reads a hand-assembled file, checks that it writes back unchanged, and returns it.
SpuiFile round_trip(const Bytes& bytes) {
  const SpuiFile file = read_spui(bytes);
  CHECK(write_spui(file) == bytes);
  return file;
}

// Round-trips a file made by one_property() and returns the property.
SpuiProperty property_of(const Bytes& rest) {
  const SpuiFile file = round_trip(one_property(rest));
  CHECK(file.objects.size() == 1 && file.objects[0].properties.size() == 1);
  if (file.objects.size() != 1 || file.objects[0].properties.size() != 1) return {};
  CHECK(file.objects[0].class_id == 0x11223344 && !file.objects[0].root);
  CHECK(file.objects[0].properties[0].id == 0x0A0B0C0D);
  return file.objects[0].properties[0];
}

template <typename T>
bool holds(const SpuiProperty& property, SpuiType type, const T& expected) {
  const T* values = std::get_if<T>(&property.values);
  return property.type() == type && values != nullptr && *values == expected;
}

void test_values() {
  CHECK(holds(property_of({2, 0, 2, 0, 1, 0}), SpuiType::Bool, std::vector<bool>{true, false}));
  CHECK(holds(property_of({3, 0, 1, 0, 0xFE}), SpuiType::Int8, std::vector<std::int8_t>{-2}));
  CHECK(holds(property_of({5, 0, 1, 0, 0xFE, 0xFF, 0xFF, 0xFF}), SpuiType::Int32, std::vector<std::int32_t>{-2}));
  CHECK(holds(property_of({7, 0, 2, 0, 0xFE, 3}), SpuiType::UInt8, std::vector<std::uint8_t>{0xFE, 3}));
  CHECK(holds(property_of({9, 0, 1, 0, 0xFE, 0xFF, 0xFF, 0xFF}), SpuiType::UInt32,
              std::vector<std::uint32_t>{0xFFFFFFFEu}));
  CHECK(holds(property_of(join({{11, 0, 2, 0}, kOneFloat, kTwoFloat})), SpuiType::Float, std::vector<float>{1, 2}));
  CHECK(holds(property_of({15, 0, 1, 0, 7, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF}), SpuiType::Point,
              std::vector<std::array<std::int32_t, 2>>{{7, -1}}));
  CHECK(holds(property_of(join({{16, 0, 1, 0}, kOneFloat, kTwoFloat, kTwoFloat, kOneFloat})), SpuiType::Rect,
              std::vector<std::array<float, 4>>{{1, 2, 2, 1}}));
  CHECK(holds(property_of(join({{17, 0, 1, 0}, kTwoFloat, kOneFloat})), SpuiType::Vector2,
              std::vector<std::array<float, 2>>{{2, 1}}));
  CHECK(holds(property_of({19, 0, 2, 0, 0xFF, 0xFF, 5, 0}), SpuiType::Reference,
              std::vector<SpuiReference>{{-1}, {5}}));
  // No values at all is still a property.
  CHECK(holds(property_of({11, 0, 0, 0}), SpuiType::Float, std::vector<float>{}));

  // A text given in the file, an empty one, and one that is looked up by table and instance.
  const SpuiProperty text = property_of(
      {18, 0, 3, 0, 2, 0, 'H', 0, 0x69, 0x26, 0, 0, 0xFF, 0xFF, 0x04, 0x03, 0x02, 0x01, 0x08, 0x07, 0x06, 0x05});
  SpuiText looked_up;
  looked_up.localized = true;
  looked_up.table = 0x01020304;
  looked_up.instance = 0x05060708;
  CHECK(holds(text, SpuiType::Text, std::vector<SpuiText>{{false, 0, 0, u"H♩"}, {}, looked_up}));
}

void test_structs() {
  // Two structures behind the unknown field: one with a float property 1, one with none.
  const SpuiProperty property =
      property_of(join({{20, 0, 2, 0, 0x7A, 0, 0, 0}, {1, 0, 1, 0, 0, 0, 11, 0, 1, 0}, kOneFloat, {0, 0}}));
  const SpuiStructs* structs = std::get_if<SpuiStructs>(&property.values);
  CHECK(property.type() == SpuiType::Struct && structs != nullptr);
  if (structs == nullptr) return;
  CHECK(structs->unknown == 0x7A && structs->items.size() == 2);
  if (structs->items.size() != 2) return;
  CHECK(structs->items[0].properties.size() == 1 && structs->items[1].properties.empty());
  CHECK(structs->items[0].properties[0].id == 1);
  CHECK(holds(structs->items[0].properties[0], SpuiType::Float, std::vector<float>{1}));
}

// An image, an atlas, a hit mask and two objects, the second a root with no properties.
const Bytes kWholeFile = join({
    kMagic, kVersion, {1, 0, 1, 0, 1, 0, 2, 0},
    {1, 0, 0, 0, 2, 0, 0, 0, 3, 0, 0, 0},                            // image: instance, type, group
    {4, 0, 0, 0, 5, 0, 0, 0, 6, 0, 0, 0},                            // atlas
    {1, 8, 0, 0, 0, 9, 0, 0, 0, 2, 0, 0, 0, 0x34, 0x12, 0xFF, 0xFF},  // hit mask: 8 by 9, two runs
    {0xAA, 0, 0, 0, 0xBB, 0, 0, 0},                                  // class IDs
    {0xF5, 0x5F, 3, 0, 1, 0, 0x0D, 0x0C, 0x0B, 0x0A, 19, 0, 1, 0, 4, 0},
    {0xF5, 0x5F, 4, 0, 0, 0x80},
    kEnd});

void test_whole_file() {
  const SpuiFile file = round_trip(kWholeFile);
  CHECK((file.images == std::vector<SpuiKey>{{1, 2, 3}}));
  CHECK((file.atlases == std::vector<SpuiKey>{{4, 5, 6}}));
  CHECK((file.hit_masks == std::vector<SpuiHitMask>{{8, 9, {0x1234, 0xFFFF}}}));
  CHECK(file.objects.size() == 2);
  if (file.objects.size() != 2) return;
  CHECK(file.objects[0].class_id == 0xAA && !file.objects[0].root && file.objects[0].properties.size() == 1);
  CHECK(file.objects[1].class_id == 0xBB && file.objects[1].root && file.objects[1].properties.empty());
  // References count through the images, atlases and hit masks before the objects.
  CHECK(file.object_index({-1}) == -1 && file.object_index({0}) == -1 && file.object_index({2}) == -1);
  CHECK(file.object_index({3}) == 0 && file.object_index({4}) == 1 && file.object_index({5}) == -1);

  // What read_spui() returns is what write_spui() needs to make the same file from nothing.
  SpuiFile built;
  built.images = {{1, 2, 3}};
  built.atlases = {{4, 5, 6}};
  built.hit_masks = {{8, 9, {0x1234, 0xFFFF}}};
  built.objects = {{0xAA, false, {{0x0A0B0C0D, std::vector<SpuiReference>{{4}}}}}, {0xBB, true, {}}};
  CHECK(built == file);
  CHECK(write_spui(built) == kWholeFile);
}

Bytes with(Bytes bytes, std::size_t at, std::uint8_t value) {
  bytes.at(at) = value;
  return bytes;
}

void test_rejects() {
  CHECK_THROWS(read_spui(Bytes{}), FormatError);
  CHECK_THROWS(read_spui(with(kWholeFile, 0, 0xB9)), FormatError);  // the mark
  CHECK_THROWS(read_spui(with(kWholeFile, 4, 2)), FormatError);     // the version
  CHECK_THROWS(read_spui(with(kWholeFile, 38, 0)), FormatError);    // a hit mask that is not run lengths
  CHECK_THROWS(read_spui(with(kWholeFile, 50, 1)), FormatError);    // more runs than the file holds
  CHECK_THROWS(read_spui(with(kWholeFile, 63, 0xF4)), FormatError); // an object's mark
  CHECK_THROWS(read_spui(with(kWholeFile, 65, 4)), FormatError);    // the second object's block first
  CHECK_THROWS(read_spui(with(kWholeFile, 87, 0xFE)), FormatError); // the end mark, where a third block would be
  CHECK_THROWS(read_spui(with(kWholeFile, 89, 0x46)), FormatError); // the end mark's second half
  CHECK_THROWS(read_spui(join({kWholeFile, {0}})), FormatError);    // a byte after the end
  // Every way of cutting the file short.
  for (std::size_t size = 0; size < kWholeFile.size(); ++size) {
    CHECK_THROWS(read_spui(Bytes(kWholeFile.begin(), kWholeFile.begin() + static_cast<std::ptrdiff_t>(size))),
                 FormatError);
  }
  CHECK_THROWS(read_spui(one_property({2, 0, 1, 0, 2})), FormatError);                 // a boolean of 2
  CHECK_THROWS(read_spui(one_property({4, 0, 1, 0, 0, 0})), FormatError);              // a type no file uses
  CHECK_THROWS(read_spui(one_property({18, 0, 1, 0, 0xFE, 0xFF})), FormatError);       // a text of length -2
  CHECK_THROWS(read_spui(one_property({11, 0, 0xFF, 0xFF})), FormatError);             // more values than bytes
  CHECK_THROWS(read_spui(one_property({20, 0, 1, 0, 0, 0, 0, 0, 0, 0x80})), FormatError);  // a structure's count
  CHECK_THROWS(read_spui(one_object({0xFF, 0x7F})), FormatError);                      // more properties than bytes
  // Lengths and counts with the top bit set are refused even when the file has the bytes for them.
  Bytes long_text = {18, 0, 1, 0, 0x00, 0x80};
  long_text.resize(long_text.size() + 2 * 0x8000, 'a');
  CHECK_THROWS(read_spui(one_property(long_text)), FormatError);
  Bytes big_struct = {20, 0, 1, 0, 0, 0, 0, 0, 0x00, 0x80};
  for (int i = 0; i < 0x8000; ++i) big_struct.insert(big_struct.end(), {0, 0, 0, 0, 11, 0, 0, 0});
  CHECK_THROWS(read_spui(one_property(big_struct)), FormatError);
}

void test_write_limits() {
  SpuiFile file;
  file.objects.resize(1);
  file.objects[0].properties = {{1, std::vector<SpuiText>{{false, 0, 0, std::u16string(0x7FFF, u'a')}}}};
  CHECK(read_spui(write_spui(file)) == file);
  file.objects[0].properties = {{1, std::vector<SpuiText>{{false, 0, 0, std::u16string(0x8000, u'a')}}}};
  CHECK_THROWS(write_spui(file), std::invalid_argument);
  file.objects[0].properties = {{1, std::vector<std::uint8_t>(0xFFFF)}};
  CHECK(read_spui(write_spui(file)) == file);
  file.objects[0].properties = {{1, std::vector<std::uint8_t>(0x10000)}};
  CHECK_THROWS(write_spui(file), std::invalid_argument);
  file.objects[0].properties.assign(0x8000, SpuiProperty{});
  CHECK_THROWS(write_spui(file), std::invalid_argument);
  file.objects[0].properties = {{1, SpuiStructs{0, {SpuiStruct{std::vector<SpuiProperty>(0x8000)}}}}};
  CHECK_THROWS(write_spui(file), std::invalid_argument);
  // The last index is taken by the mark that ends the blocks.
  file.objects.assign(0xFFFF, SpuiObject{});
  CHECK(read_spui(write_spui(file)) == file);
  file.images.resize(1);
  CHECK_THROWS(write_spui(file), std::invalid_argument);
}

}  // namespace

int main() {
  test_values();
  test_structs();
  test_whole_file();
  test_rejects();
  test_write_limits();
  return check_result();
}
