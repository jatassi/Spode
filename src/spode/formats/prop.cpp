#include "spode/formats/prop.hpp"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <stdexcept>
#include <type_traits>
#include <utility>

#include "spode/formats/format_error.hpp"

namespace spode::formats {
namespace {

// SporeModder FX reads no values for an array with this flag. No file in the
// game sets it, so it is rejected instead.
constexpr std::uint16_t kNoValuesFlag = 0x0040;
constexpr std::size_t kTextUnits = 256;

struct TypeInfo {
  PropType type;
  std::size_t alternative;  // index into PropValues
  std::uint32_t item_size;  // the item size an array header declares
  std::size_t padding;      // bytes after a single value
};

// An array of strings declares 16 bytes an item, whatever the strings' lengths.
constexpr TypeInfo kTypes[] = {
    {PropType::Bool, 0, 1, 0},       {PropType::Int32, 1, 4, 0},        {PropType::UInt32, 2, 4, 0},
    {PropType::Float, 3, 4, 0},      {PropType::String8, 4, 16, 0},     {PropType::String16, 5, 16, 0},
    {PropType::Key, 6, 12, 4},       {PropType::Text, 7, 520, 0},       {PropType::Vector2, 8, 8, 8},
    {PropType::Vector3, 9, 12, 4},   {PropType::ColorRgb, 9, 12, 4},    {PropType::Vector4, 10, 16, 0},
    {PropType::ColorRgba, 10, 16, 0}, {PropType::Transform, 11, 56, 0}, {PropType::BBox, 12, 24, 0},
    {PropType::Unknown0, 13, 16, 0},
};

const TypeInfo* find_type(PropType type) {
  const auto found = std::find_if(std::begin(kTypes), std::end(kTypes), [&](const TypeInfo& t) { return t.type == type; });
  return found == std::end(kTypes) ? nullptr : found;
}

class Reader {
 public:
  explicit Reader(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}
  std::size_t left() const { return bytes_.size() - at_; }
  std::size_t position() const { return at_; }
  std::span<const std::uint8_t> take(std::size_t count) {
    if (count > left()) throw FormatError("prop: the file ends inside a property");
    at_ += count;
    return bytes_.subspan(at_ - count, count);
  }
  std::uint32_t big(std::size_t width) {
    std::uint32_t value = 0;
    for (const std::uint8_t byte : take(width)) value = (value << 8) | byte;
    return value;
  }
  std::uint32_t little(std::size_t width) {
    std::uint32_t value = 0, shift = 0;
    for (const std::uint8_t byte : take(width)) value |= std::uint32_t{byte} << std::exchange(shift, shift + 8);
    return value;
  }

 private:
  std::span<const std::uint8_t> bytes_;
  std::size_t at_ = 0;
};

using Bytes = std::vector<std::uint8_t>;

void put_big(Bytes& out, std::size_t width, std::uint32_t value) {
  for (std::size_t i = width; i-- > 0;) out.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
}
void put_little(Bytes& out, std::size_t width, std::uint32_t value) {
  for (std::size_t i = 0; i < width; ++i) out.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
}

// get() and put() for one value of each representation.
void get(Reader& in, bool& value) {
  const std::uint32_t byte = in.big(1);
  if (byte > 1) throw FormatError("prop: a boolean is neither 0 nor 1");
  value = byte == 1;
}
void put(Bytes& out, bool value) { out.push_back(value ? 1 : 0); }

void get(Reader& in, std::int32_t& value) { value = static_cast<std::int32_t>(in.big(4)); }
void put(Bytes& out, std::int32_t value) { put_big(out, 4, static_cast<std::uint32_t>(value)); }
void get(Reader& in, std::uint32_t& value) { value = in.big(4); }
void put(Bytes& out, std::uint32_t value) { put_big(out, 4, value); }
void get(Reader& in, float& value) { value = std::bit_cast<float>(in.big(4)); }
void put(Bytes& out, float value) { put_big(out, 4, std::bit_cast<std::uint32_t>(value)); }

void get(Reader& in, std::string& value) {
  const auto bytes = in.take(in.big(4));
  value.assign(bytes.begin(), bytes.end());
}
void put(Bytes& out, const std::string& value) {
  put_big(out, 4, static_cast<std::uint32_t>(value.size()));
  out.insert(out.end(), value.begin(), value.end());
}

// The length counts UTF-16 units.
void get(Reader& in, std::u16string& value) {
  const std::uint32_t units = in.big(4);
  if (units > in.left() / 2) throw FormatError("prop: the file ends inside a string");
  value.resize(units);
  for (char16_t& unit : value) unit = static_cast<char16_t>(in.little(2));
}
void put(Bytes& out, const std::u16string& value) {
  put_big(out, 4, static_cast<std::uint32_t>(value.size()));
  for (const char16_t unit : value) put_little(out, 2, unit);
}

void get(Reader& in, PropKey& value) {
  value.instance = in.little(4);
  value.type = in.little(4);
  value.group = in.little(4);
}
void put(Bytes& out, const PropKey& value) {
  for (const std::uint32_t id : {value.instance, value.type, value.group}) put_little(out, 4, id);
}

void get(Reader& in, PropText& value) {
  value.table = in.little(4);
  value.instance = in.little(4);
  bool ended = false;
  for (std::size_t i = 0; i < kTextUnits; ++i) {
    const auto unit = static_cast<char16_t>(in.little(2));
    if (ended && unit != 0) throw FormatError("prop: a text has data after its terminator");
    if (unit == 0) ended = true;
    if (!ended) value.text.push_back(unit);
  }
  if (!ended) throw FormatError("prop: a text has no terminator");
}
void put(Bytes& out, const PropText& value) {
  if (value.text.size() >= kTextUnits || value.text.find(u'\0') != std::u16string::npos) {
    throw std::invalid_argument("prop: a text is longer than 255 units or contains a zero unit");
  }
  put_little(out, 4, value.table);
  put_little(out, 4, value.instance);
  for (std::size_t i = 0; i < kTextUnits; ++i) put_little(out, 2, i < value.text.size() ? value.text[i] : 0);
}

float get_float(Reader& in) { return std::bit_cast<float>(in.little(4)); }
void put_float(Bytes& out, float value) { put_little(out, 4, std::bit_cast<std::uint32_t>(value)); }

template <std::size_t N>
void get(Reader& in, std::array<float, N>& value) {
  for (float& component : value) component = get_float(in);
}
template <std::size_t N>
void put(Bytes& out, const std::array<float, N>& value) {
  for (const float component : value) put_float(out, component);
}

void get(Reader& in, std::array<std::uint8_t, 16>& value) {
  const auto bytes = in.take(value.size());
  std::copy(bytes.begin(), bytes.end(), value.begin());
}
void put(Bytes& out, const std::array<std::uint8_t, 16>& value) { out.insert(out.end(), value.begin(), value.end()); }

void get(Reader& in, PropTransform& value) {
  value.flags = static_cast<std::uint16_t>(in.little(2));
  value.count = static_cast<std::uint16_t>(in.little(2));
  get(in, value.offset);
  value.scale = get_float(in);
  get(in, value.rotation);
}
void put(Bytes& out, const PropTransform& value) {
  put_little(out, 2, value.flags);
  put_little(out, 2, value.count);
  put(out, value.offset);
  put_float(out, value.scale);
  put(out, value.rotation);
}

void get(Reader& in, PropBBox& value) {
  get(in, value.min);
  get(in, value.max);
}
void put(Bytes& out, const PropBBox& value) {
  put(out, value.min);
  put(out, value.max);
}

template <std::size_t I = 0>
PropValues read_values(Reader& in, const TypeInfo& type, std::size_t count) {
  if constexpr (I < std::variant_size_v<PropValues>) {
    if (type.alternative != I) return read_values<I + 1>(in, type, count);
    std::variant_alternative_t<I, PropValues> values;
    // A string takes at least its four-byte length and any other value its item size, which bounds the
    // count before memory is set aside for it.
    const bool is_string = type.type == PropType::String8 || type.type == PropType::String16;
    if (count > in.left() / (is_string ? 4 : type.item_size)) {
      throw FormatError("prop: a property declares more values than the file holds");
    }
    values.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
      typename std::variant_alternative_t<I, PropValues>::value_type value{};
      get(in, value);
      values.push_back(std::move(value));
    }
    return values;
  } else {
    throw std::logic_error("prop: no such value representation");
  }
}

PropertyList read_list(Reader& in) {
  PropertyList list;
  const std::uint32_t count = in.big(4);
  // A property takes at least nine bytes.
  if (count > in.left() / 9) throw FormatError("prop: the file declares more properties than it holds");
  list.properties.reserve(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    Property property;
    property.id = in.big(4);
    property.type = static_cast<PropType>(in.big(2));
    property.flags = static_cast<std::uint16_t>(in.big(2));
    const TypeInfo* info = find_type(property.type);
    if (info == nullptr) {
      throw FormatError("prop: property type " + std::to_string(static_cast<unsigned>(property.type)) + " is not supported");
    }
    if (!property.is_array()) {
      property.values = read_values(in, *info, 1);
      const auto padding = in.take(info->padding);
      property.padding.assign(padding.begin(), padding.end());
    } else {
      if ((property.flags & kNoValuesFlag) != 0) throw FormatError("prop: an array without values is not supported");
      if (property.type == PropType::Unknown0) throw FormatError("prop: an array of type 0 is not supported");
      const std::uint32_t items = in.big(4);
      if (in.big(4) != info->item_size) throw FormatError("prop: an array declares an unexpected item size");
      property.values = read_values(in, *info, items);
    }
    list.properties.push_back(std::move(property));
  }
  return list;
}

}  // namespace

PropertyList read_prop(std::span<const std::uint8_t> file) {
  Reader in(file);
  PropertyList list = read_list(in);
  if (in.left() != 0) throw FormatError("prop: there are bytes after the last property");
  return list;
}

PropertyList read_prop_prefix(std::span<const std::uint8_t> data, std::size_t& size) {
  Reader in(data);
  PropertyList list = read_list(in);
  size = in.position();
  return list;
}

std::vector<std::uint8_t> write_prop(const PropertyList& list) {
  Bytes out;
  put_big(out, 4, static_cast<std::uint32_t>(list.properties.size()));
  for (const Property& property : list.properties) {
    const TypeInfo* info = find_type(property.type);
    if (info == nullptr) throw std::invalid_argument("prop: unknown property type");
    if (property.values.index() != info->alternative) {
      throw std::invalid_argument("prop: a property's values do not match its type");
    }
    const std::size_t count = std::visit([](const auto& values) { return values.size(); }, property.values);
    if (property.is_array() ? !property.padding.empty() : (count != 1 || property.padding.size() != info->padding)) {
      throw std::invalid_argument("prop: a property has the wrong number of values or padding bytes");
    }
    if (property.is_array() && ((property.flags & kNoValuesFlag) != 0 || property.type == PropType::Unknown0)) {
      throw std::invalid_argument("prop: an array without values or of type 0 is not supported");
    }
    put_big(out, 4, property.id);
    put_big(out, 2, static_cast<std::uint16_t>(property.type));
    put_big(out, 2, property.flags);
    if (property.is_array()) {
      put_big(out, 4, static_cast<std::uint32_t>(count));
      put_big(out, 4, info->item_size);
    }
    std::visit(
        [&](const auto& values) {
          for (const typename std::decay_t<decltype(values)>::value_type& value : values) put(out, value);
        },
        property.values);
    out.insert(out.end(), property.padding.begin(), property.padding.end());
  }
  return out;
}

}  // namespace spode::formats
