#include "spode/formats/prop.hpp"

#include <algorithm>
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
using Vec2 = std::array<float, 2>;
using Vec3 = std::array<float, 3>;
using Vec4 = std::array<float, 4>;

namespace {

Bytes join(std::initializer_list<Bytes> parts) {
  Bytes out;
  for (const Bytes& part : parts) out.insert(out.end(), part.begin(), part.end());
  return out;
}

// A file holding one property: the count, then the property's bytes.
Bytes one(const Bytes& property) { return join({{0, 0, 0, 1}, property}); }

// Reads a hand-assembled file, checks that it writes back unchanged, and returns its only property.
Property round_trip(const Bytes& file) {
  const PropertyList list = read_prop(file);
  CHECK(write_prop(list) == file);
  CHECK(list.properties.size() == 1);
  return list.properties.empty() ? Property{} : list.properties.front();
}

template <typename T>
const T* values(const Property& property) {
  return std::get_if<T>(&property.values);
}

const Bytes kOneFloat = {0x3F, 0x80, 0x00, 0x00};       // 1.0, big-endian
const Bytes kOneFloatLittle = {0x00, 0x00, 0x80, 0x3F};  // 1.0, little-endian
const Bytes kTwoFloatLittle = {0x00, 0x00, 0x00, 0x40};  // 2.0, little-endian

void test_single_values() {
  // Each file is: ID, type, flags, value.
  Property p = round_trip(one({0x11, 0x22, 0x33, 0x44, 0, 0x01, 0, 0x0D, 1}));
  CHECK(p.id == 0x11223344 && p.type == PropType::Bool && p.flags == 0x000D && !p.is_array());
  CHECK(values<std::vector<bool>>(p) && *values<std::vector<bool>>(p) == std::vector<bool>{true});

  p = round_trip(one({0, 0, 0, 1, 0, 0x09, 0, 0, 0xFF, 0xFF, 0xFF, 0xFE}));
  CHECK(values<std::vector<std::int32_t>>(p) && values<std::vector<std::int32_t>>(p)->front() == -2);

  p = round_trip(one({0, 0, 0, 1, 0, 0x0A, 0, 0, 0xFF, 0xFF, 0xFF, 0xFE}));
  CHECK(values<std::vector<std::uint32_t>>(p) && values<std::vector<std::uint32_t>>(p)->front() == 0xFFFFFFFEu);

  p = round_trip(one(join({{0, 0, 0, 1, 0, 0x0D, 0, 0}, kOneFloat})));
  CHECK(values<std::vector<float>>(p) && values<std::vector<float>>(p)->front() == 1.0f);

  p = round_trip(one({0, 0, 0, 1, 0, 0x12, 0, 0, 0, 0, 0, 2, 'h', 'i'}));
  CHECK(values<std::vector<std::string>>(p) && values<std::vector<std::string>>(p)->front() == "hi");

  // The length counts units, and units are little-endian.
  p = round_trip(one({0, 0, 0, 1, 0, 0x13, 0, 0, 0, 0, 0, 2, 'h', 0, 0xAC, 0x20}));
  CHECK(values<std::vector<std::u16string>>(p) && values<std::vector<std::u16string>>(p)->front() == u"h€");

  // A key is instance, type, group, little-endian, then four bytes that are kept.
  p = round_trip(one({0, 0, 0, 1, 0, 0x20, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0, 3, 0, 0, 0, 0xDE, 0xAD, 0xBE, 0xEF}));
  CHECK(values<std::vector<PropKey>>(p) && values<std::vector<PropKey>>(p)->front() == (PropKey{1, 2, 3}));
  CHECK(p.padding == Bytes({0xDE, 0xAD, 0xBE, 0xEF}));

  p = round_trip(one(join({{0, 0, 0, 1, 0, 0x30, 0, 0}, kOneFloatLittle, kTwoFloatLittle, {1, 2, 3, 4, 5, 6, 7, 8}})));
  CHECK(values<std::vector<Vec2>>(p) &&
        values<std::vector<Vec2>>(p)->front() == (Vec2{1.0f, 2.0f}));
  CHECK(p.padding.size() == 8 && p.padding[7] == 8);

  for (const std::uint8_t type : {0x31, 0x32}) {  // Vector3 and ColorRgb
    p = round_trip(one(join({{0, 0, 0, 1, 0, type, 0, 0}, kOneFloatLittle, kTwoFloatLittle, kOneFloatLittle, {9, 9, 9, 9}})));
    CHECK(static_cast<std::uint8_t>(p.type) == type && p.padding == Bytes(4, 9));
    CHECK(values<std::vector<Vec3>>(p) &&
          values<std::vector<Vec3>>(p)->front() == (Vec3{1.0f, 2.0f, 1.0f}));
  }
  for (const std::uint8_t type : {0x33, 0x34}) {  // Vector4 and ColorRgba
    p = round_trip(one(join({{0, 0, 0, 1, 0, type, 0, 0}, kOneFloatLittle, kTwoFloatLittle, kOneFloatLittle, kTwoFloatLittle})));
    CHECK(p.padding.empty() && values<std::vector<Vec4>>(p) &&
          values<std::vector<Vec4>>(p)->front() == (Vec4{1.0f, 2.0f, 1.0f, 2.0f}));
  }
}

void test_arrays() {
  // An array is: ID, type, flags, count, item size, values.
  Property p = round_trip(one({0, 0, 0, 5, 0, 0x01, 0, 0x1C, 0, 0, 0, 3, 0, 0, 0, 1, 1, 0, 1}));
  CHECK(p.is_array() && p.flags == 0x001C);
  CHECK(values<std::vector<bool>>(p) && *values<std::vector<bool>>(p) == std::vector<bool>({true, false, true}));

  p = round_trip(one({0, 0, 0, 5, 0, 0x09, 0, 0x9C, 0, 0, 0, 0, 0, 0, 0, 4}));  // empty
  CHECK(values<std::vector<std::int32_t>>(p) && values<std::vector<std::int32_t>>(p)->empty());

  p = round_trip(one({0, 0, 0, 5, 0, 0x0A, 0, 0x20, 0, 0, 0, 2, 0, 0, 0, 4, 0, 0, 0, 1, 0xFF, 0, 0, 0}));  // flag 0x20 alone
  CHECK(p.is_array() && values<std::vector<std::uint32_t>>(p) &&
        *values<std::vector<std::uint32_t>>(p) == std::vector<std::uint32_t>({1, 0xFF000000u}));

  p = round_trip(one(join({{0, 0, 0, 5, 0, 0x0D, 0, 0x1C, 0, 0, 0, 2, 0, 0, 0, 4}, kOneFloat, kOneFloat})));
  CHECK(values<std::vector<float>>(p) && *values<std::vector<float>>(p) == std::vector<float>({1.0f, 1.0f}));

  p = round_trip(one({0, 0, 0, 5, 0, 0x13, 0, 0x1C, 0, 0, 0, 2, 0, 0, 0, 16, 0, 0, 0, 1, 'a', 0, 0, 0, 0, 1, 'b', 0}));
  CHECK(values<std::vector<std::u16string>>(p) &&
        *values<std::vector<std::u16string>>(p) == std::vector<std::u16string>({u"a", u"b"}));

  // Vectors and colors in an array are packed, with the item size their component count gives.
  p = round_trip(one(join({{0, 0, 0, 5, 0, 0x30, 0, 0x1C, 0, 0, 0, 2, 0, 0, 0, 8}, kOneFloatLittle, kTwoFloatLittle,
                           kTwoFloatLittle, kOneFloatLittle})));
  CHECK(p.padding.empty() && values<std::vector<Vec2>>(p) &&
        *values<std::vector<Vec2>>(p) == std::vector<Vec2>({{1.0f, 2.0f}, {2.0f, 1.0f}}));
  for (const std::uint8_t type : {0x31, 0x32}) {
    p = round_trip(one(join({{0, 0, 0, 5, 0, type, 0, 0x1C, 0, 0, 0, 2, 0, 0, 0, 12}, kOneFloatLittle, Bytes(8),
                             Bytes(8), kTwoFloatLittle})));
    CHECK(p.padding.empty() && values<std::vector<Vec3>>(p) &&
          *values<std::vector<Vec3>>(p) == std::vector<Vec3>({{1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 2.0f}}));
  }
  for (const std::uint8_t type : {0x33, 0x34}) {
    p = round_trip(one(join({{0, 0, 0, 5, 0, type, 0, 0x1C, 0, 0, 0, 2, 0, 0, 0, 16}, kOneFloatLittle, Bytes(12),
                             Bytes(12), kTwoFloatLittle})));
    CHECK(values<std::vector<Vec4>>(p) &&
          *values<std::vector<Vec4>>(p) == std::vector<Vec4>({{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 2.0f}}));
  }

  p = round_trip(one({0, 0, 0, 5, 0, 0x12, 0, 0x30, 0, 0, 0, 2, 0, 0, 0, 16, 0, 0, 0, 1, 'a', 0, 0, 0, 0}));
  CHECK(values<std::vector<std::string>>(p) && *values<std::vector<std::string>>(p) == std::vector<std::string>({"a", ""}));

  // Keys in an array have no bytes between them.
  p = round_trip(one({0, 0, 0, 5, 0, 0x20, 0, 0x1C, 0, 0, 0, 2, 0, 0, 0, 12, 1, 0, 0, 0, 2, 0, 0, 0, 3, 0, 0, 0,
                      4, 0, 0, 0, 5, 0, 0, 0, 6, 0, 0, 0}));
  CHECK(p.padding.empty() && values<std::vector<PropKey>>(p) &&
        *values<std::vector<PropKey>>(p) == std::vector<PropKey>({{1, 2, 3}, {4, 5, 6}}));

  // A text is two IDs and 256 units, of which the ones before the first zero are the text.
  Bytes text = {0, 0, 0, 5, 0, 0x22, 0, 0x1C, 0, 0, 0, 1, 0, 0, 2, 8, 0x0A, 0, 0, 0, 0x0B, 0, 0, 0, 'o', 0, 'k', 0};
  text.resize(text.size() + 508);
  p = round_trip(one(text));
  CHECK(values<std::vector<PropText>>(p) && values<std::vector<PropText>>(p)->front() == (PropText{10, 11, u"ok"}));

  p = round_trip(one(join({{0, 0, 0, 5, 0, 0x38, 0, 0x1C, 0, 0, 0, 1, 0, 0, 0, 56, 6, 0, 3, 0}, kOneFloatLittle,
                           kTwoFloatLittle, kOneFloatLittle, kTwoFloatLittle, Bytes(32), kOneFloatLittle})));
  const auto* transforms = values<std::vector<PropTransform>>(p);
  CHECK(transforms && transforms->front().flags == 6 && transforms->front().count == 3);
  CHECK(transforms && transforms->front().offset == (Vec3{1.0f, 2.0f, 1.0f}));
  CHECK(transforms && transforms->front().scale == 2.0f && transforms->front().rotation[8] == 1.0f);

  p = round_trip(one(join({{0, 0, 0, 5, 0, 0x39, 0, 0x1C, 0, 0, 0, 1, 0, 0, 0, 24}, kOneFloatLittle, Bytes(8),
                           Bytes(8), kTwoFloatLittle})));
  CHECK(values<std::vector<PropBBox>>(p) && values<std::vector<PropBBox>>(p)->front().min[0] == 1.0f &&
        values<std::vector<PropBBox>>(p)->front().max[2] == 2.0f);
}

// Text, Transform and BBox as single values: the value alone, with no array header and no padding.
void test_large_single_values() {
  Bytes text = {0, 0, 0, 5, 0, 0x22, 0, 0, 0x0A, 0, 0, 0, 0x0B, 0, 0, 0, 'o', 0, 'k', 0};
  text.resize(8 + 520);
  Property p = round_trip(one(text));
  CHECK(!p.is_array() && p.padding.empty() && values<std::vector<PropText>>(p) &&
        *values<std::vector<PropText>>(p) == std::vector<PropText>({{10, 11, u"ok"}}));

  p = round_trip(one(join({{0, 0, 0, 5, 0, 0x38, 0, 0, 4, 0, 1, 0}, Bytes(12), kTwoFloatLittle, Bytes(36)})));
  CHECK(p.padding.empty() && values<std::vector<PropTransform>>(p) &&
        values<std::vector<PropTransform>>(p)->size() == 1 && values<std::vector<PropTransform>>(p)->front().scale == 2.0f);

  p = round_trip(one(join({{0, 0, 0, 5, 0, 0x39, 0, 0}, Bytes(20), kOneFloatLittle})));
  CHECK(p.padding.empty() && values<std::vector<PropBBox>>(p) && values<std::vector<PropBBox>>(p)->size() == 1 &&
        values<std::vector<PropBBox>>(p)->front().max[2] == 1.0f);
}

void test_lists() {
  CHECK(read_prop(Bytes{0, 0, 0, 0}).properties.empty());
  CHECK(write_prop(PropertyList{}) == Bytes({0, 0, 0, 0}));
  // Properties keep the order they have in the file, whatever their IDs.
  const Bytes file = {0, 0, 0, 2, 0, 0, 0, 9, 0, 0x01, 0, 0, 1, 0, 0, 0, 7, 0, 0x09, 0, 0, 0, 0, 0, 42};
  const PropertyList list = read_prop(file);
  CHECK(list.properties.size() == 2 && list.properties[0].id == 9 && list.properties[1].id == 7);
  CHECK(write_prop(list) == file);
}

void test_read_rejects_malformed_files() {
  CHECK_THROWS(read_prop(Bytes{0, 0}), FormatError);                                        // no count
  CHECK_THROWS(read_prop(Bytes{0, 0, 0, 1}), FormatError);                                  // count without a property
  CHECK_THROWS(read_prop(Bytes{0xFF, 0xFF, 0xFF, 0xFF, 0, 0, 0, 1}), FormatError);          // absurd count
  CHECK_THROWS(read_prop(one({0, 0, 0, 1, 0, 0x09, 0, 0, 0, 0, 0})), FormatError);          // value cut short
  CHECK_THROWS(read_prop(one({0, 0, 0, 1, 0, 0x01, 0, 0, 1, 0})), FormatError);             // trailing byte
  CHECK_THROWS(read_prop(one({0, 0, 0, 1, 0, 0x01, 0, 0, 2})), FormatError);                // boolean of 2
  CHECK_THROWS(read_prop(one({0, 0, 0, 1, 0, 0x0E, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0})), FormatError);  // a type no file uses
  CHECK_THROWS(read_prop(one({0, 0, 0, 1, 0, 0x20, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0, 3, 0, 0, 0})), FormatError);  // no padding
  CHECK_THROWS(read_prop(one({0, 0, 0, 1, 0, 0x09, 0, 0x1C, 0, 0, 0, 1, 0, 0, 0, 8, 0, 0, 0, 1})), FormatError);  // item size
  CHECK_THROWS(read_prop(one({0, 0, 0, 1, 0, 0x09, 0, 0x1C, 0xFF, 0xFF, 0xFF, 0xFF, 0, 0, 0, 4})), FormatError);  // array count
  CHECK_THROWS(read_prop(one({0, 0, 0, 1, 0, 0x09, 0, 0x1C, 0, 0, 0, 3, 0, 0, 0, 4, 0, 0, 0, 1, 0, 0, 0, 2, 0})), FormatError);  // short array
  CHECK_THROWS(read_prop(one({0, 0, 0, 1, 0, 0x09, 0, 0x5C, 0, 0, 0, 0, 0, 0, 0, 4})), FormatError);  // the no-values flag
  CHECK_THROWS(read_prop(one({0, 0, 0, 1, 0, 0x13, 0, 0, 0x80, 0, 0, 1, 'a', 0})), FormatError);  // string length
  // A text with a unit after its terminator, and one with no terminator.
  Bytes text = {0, 0, 0, 5, 0, 0x22, 0, 0x1C, 0, 0, 0, 1, 0, 0, 2, 8, 0, 0, 0, 0, 0, 0, 0, 0, 'o', 0, 0, 0, 'k', 0};
  text.resize(16 + 520);
  CHECK_THROWS(read_prop(one(text)), FormatError);
  std::fill(text.begin() + 24, text.end(), std::uint8_t{'x'});
  CHECK_THROWS(read_prop(one(text)), FormatError);
}

// Type 0, which only the models of adventures have: one value of 16 bytes kept as they are.
void test_unknown0() {
  Bytes slot(16);
  for (std::size_t i = 0; i < slot.size(); ++i) slot[i] = static_cast<std::uint8_t>(0xA0 + i);
  const Bytes file = one(join({{0x04, 0x05, 0x39, 0xD4, 0, 0, 0, 0}, slot}));
  const Property p = round_trip(file);
  CHECK(p.id == 0x040539D4 && p.type == PropType::Unknown0 && p.flags == 0 && p.padding.empty());
  const auto* kept = values<std::vector<std::array<std::uint8_t, 16>>>(p);
  CHECK(kept != nullptr && kept->size() == 1 && std::equal(slot.begin(), slot.end(), kept->front().begin()));
  // A slot cut short, and an array of the type, which no file has.
  CHECK_THROWS(read_prop(Bytes(file.begin(), file.end() - 1)), FormatError);
  CHECK_THROWS(read_prop(one(join({{0, 0, 0, 1, 0, 0, 0, 0x1C, 0, 0, 0, 1, 0, 0, 0, 16}, slot}))), FormatError);
  Property array = p;
  array.flags = 0x001C;
  CHECK_THROWS(write_prop(PropertyList{{array}}), std::invalid_argument);
  Property wrong = p;
  wrong.values = std::vector<std::int32_t>{1};
  CHECK_THROWS(write_prop(PropertyList{{wrong}}), std::invalid_argument);
}

// A PROP file with other data after it: the reader reports where the file ends.
void test_prefix() {
  const Bytes file = join({{0, 0, 0, 2}, {0, 0, 0, 1, 0, 0x09, 0, 0, 0, 0, 0, 7}, {0, 0, 0, 2, 0, 0x01, 0, 0, 1}});
  std::size_t size = 0;
  const PropertyList list = read_prop_prefix(join({file, {0xDE, 0xAD}}), size);
  CHECK(size == file.size() && list == read_prop(file));
  size = 0;
  CHECK(read_prop_prefix(file, size) == list && size == file.size());  // nothing after it
  CHECK_THROWS(read_prop_prefix(Bytes(file.begin(), file.end() - 1), size), FormatError);
  CHECK_THROWS(read_prop(join({file, {0xDE, 0xAD}})), FormatError);  // read_prop() still refuses trailing bytes
}

void test_write_rejects_unrepresentable_properties() {
  const auto write_one = [](const Property& property) { return write_prop(PropertyList{{property}}); };
  Property p;
  p.type = PropType::Int32;
  p.values = std::vector<std::int32_t>{1};
  CHECK(write_one(p) == one({0, 0, 0, 0, 0, 0x09, 0, 0, 0, 0, 0, 1}));
  p.values = std::vector<std::uint32_t>{1};  // the wrong kind of value for Int32
  CHECK_THROWS(write_one(p), std::invalid_argument);
  p.values = std::vector<std::int32_t>{1, 2};  // two values without an array flag
  CHECK_THROWS(write_one(p), std::invalid_argument);
  p.flags = 0x001C;
  CHECK(write_one(p) == one({0, 0, 0, 0, 0, 0x09, 0, 0x1C, 0, 0, 0, 2, 0, 0, 0, 4, 0, 0, 0, 1, 0, 0, 0, 2}));
  p.padding = {0};  // arrays have no padding
  CHECK_THROWS(write_one(p), std::invalid_argument);
  p.padding.clear();
  p.flags = 0x005C;
  CHECK_THROWS(write_one(p), std::invalid_argument);
  p.type = static_cast<PropType>(0x0E);
  CHECK_THROWS(write_one(p), std::invalid_argument);

  Property key;
  key.type = PropType::Key;
  key.values = std::vector<PropKey>{{1, 2, 3}};
  CHECK_THROWS(write_one(key), std::invalid_argument);  // a single key needs its four padding bytes
  key.padding.assign(4, 0);
  CHECK(write_one(key).size() == 4 + 8 + 16);

  Property text;
  text.type = PropType::Text;
  text.flags = 0x001C;
  text.values = std::vector<PropText>{{1, 2, std::u16string(255, u'a')}};
  CHECK(read_prop(write_one(text)).properties.front() == text);
  text.values = std::vector<PropText>{{1, 2, std::u16string(256, u'a')}};
  CHECK_THROWS(write_one(text), std::invalid_argument);
  text.values = std::vector<PropText>{{1, 2, std::u16string(u"a\0b", 3)}};
  CHECK_THROWS(write_one(text), std::invalid_argument);
}

}  // namespace

int main() {
  test_single_values();
  test_arrays();
  test_large_single_values();
  test_lists();
  test_read_rejects_malformed_files();
  test_unknown0();
  test_prefix();
  test_write_rejects_unrepresentable_properties();
  return check_result();
}
