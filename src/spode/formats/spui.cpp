#include "spode/formats/spui.hpp"

#include <bit>
#include <stdexcept>
#include <utility>

#include "spode/formats/format_error.hpp"

namespace spode::formats {
namespace {

constexpr std::uint32_t kMagic = 0xE3FE3FB8;
constexpr std::uint32_t kEndMagic = 0x1C01C047;
// Comes before each object's properties, and before the end mark.
constexpr std::uint16_t kBlockMagic = 0x5FF5;
constexpr std::uint16_t kNoMoreBlocks = 0xFFFF;
constexpr std::uint16_t kRootFlag = 0x8000;
constexpr std::uint16_t kLocalizedText = 0xFFFF;

// The type codes, in the order of SpuiValues' alternatives.
constexpr SpuiType kTypes[] = {SpuiType::Bool,  SpuiType::Int8,  SpuiType::Int32,   SpuiType::UInt8,
                               SpuiType::UInt32, SpuiType::Float, SpuiType::Point,   SpuiType::Rect,
                               SpuiType::Vector2, SpuiType::Text, SpuiType::Reference, SpuiType::Struct};
static_assert(std::size(kTypes) == std::variant_size_v<SpuiValues>);

class Reader {
 public:
  explicit Reader(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}
  std::size_t left() const { return bytes_.size() - at_; }
  std::uint32_t little(std::size_t width) {
    if (width > left()) throw FormatError("spui: the file ends early");
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < width; ++i) value |= std::uint32_t{bytes_[at_ + i]} << (8 * i);
    at_ += width;
    return value;
  }
  std::uint16_t u16() { return static_cast<std::uint16_t>(little(2)); }
  std::uint32_t u32() { return little(4); }

 private:
  std::span<const std::uint8_t> bytes_;
  std::size_t at_ = 0;
};

using Bytes = std::vector<std::uint8_t>;

void put_little(Bytes& out, std::size_t width, std::uint32_t value) {
  for (std::size_t i = 0; i < width; ++i) out.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
}

// Checks that a count fits the field it is written to, and returns it.
std::uint32_t fits(std::size_t count, std::size_t limit, const char* what) {
  if (count > limit) throw std::invalid_argument(std::string("spui: too many ") + what);
  return static_cast<std::uint32_t>(count);
}

// get() and put() for one value of each representation.
void get(Reader& in, bool& value) {
  const std::uint32_t byte = in.little(1);
  if (byte > 1) throw FormatError("spui: a boolean is neither 0 nor 1");
  value = byte == 1;
}
void put(Bytes& out, bool value) { out.push_back(value ? 1 : 0); }
void get(Reader& in, std::int8_t& value) { value = static_cast<std::int8_t>(in.little(1)); }
void put(Bytes& out, std::int8_t value) { out.push_back(static_cast<std::uint8_t>(value)); }
void get(Reader& in, std::uint8_t& value) { value = static_cast<std::uint8_t>(in.little(1)); }
void put(Bytes& out, std::uint8_t value) { out.push_back(value); }
void get(Reader& in, std::int32_t& value) { value = static_cast<std::int32_t>(in.u32()); }
void put(Bytes& out, std::int32_t value) { put_little(out, 4, static_cast<std::uint32_t>(value)); }
void get(Reader& in, std::uint32_t& value) { value = in.u32(); }
void put(Bytes& out, std::uint32_t value) { put_little(out, 4, value); }
void get(Reader& in, float& value) { value = std::bit_cast<float>(in.u32()); }
void put(Bytes& out, float value) { put_little(out, 4, std::bit_cast<std::uint32_t>(value)); }
void get(Reader& in, SpuiReference& value) { value.index = static_cast<std::int16_t>(in.u16()); }
void put(Bytes& out, SpuiReference value) { put_little(out, 2, static_cast<std::uint16_t>(value.index)); }

template <typename T, std::size_t N>
void get(Reader& in, std::array<T, N>& value) {
  for (T& part : value) get(in, part);
}
template <typename T, std::size_t N>
void put(Bytes& out, const std::array<T, N>& value) {
  for (const T part : value) put(out, part);
}

void get(Reader& in, SpuiKey& key) {
  key.instance = in.u32();
  key.type = in.u32();
  key.group = in.u32();
}
void put(Bytes& out, const SpuiKey& key) {
  put_little(out, 4, key.instance);
  put_little(out, 4, key.type);
  put_little(out, 4, key.group);
}

void get(Reader& in, SpuiText& value) {
  const std::uint16_t length = in.u16();
  if (length == kLocalizedText) {
    value.localized = true;
    value.table = in.u32();
    value.instance = in.u32();
    return;
  }
  if (length > 0x7FFF) throw FormatError("spui: a text has a negative length");
  if (std::size_t{length} * 2 > in.left()) throw FormatError("spui: the file ends early");
  value.text.resize(length);
  for (char16_t& unit : value.text) unit = static_cast<char16_t>(in.u16());
}
void put(Bytes& out, const SpuiText& value) {
  if (value.localized) {
    put_little(out, 2, kLocalizedText);
    put_little(out, 4, value.table);
    put_little(out, 4, value.instance);
    return;
  }
  put_little(out, 2, fits(value.text.size(), 0x7FFF, "units in a text"));
  for (const char16_t unit : value.text) put_little(out, 2, unit);
}

std::vector<SpuiProperty> get_properties(Reader& in, std::size_t count, int depth);
void put_properties(Bytes& out, const std::vector<SpuiProperty>& properties);

// Each kind of values is read after its count; `in.left()` bounds the count so
// that a damaged file cannot ask for more memory than its own size.
template <typename T>
void get_values(Reader& in, std::vector<T>& values, std::size_t count, int) {
  if (count > in.left()) throw FormatError("spui: the file ends early");
  values.resize(count);
  for (std::size_t i = 0; i < count; ++i) {
    T value{};
    get(in, value);
    values[i] = std::move(value);
  }
}
void get_values(Reader& in, SpuiStructs& structs, std::size_t count, int depth) {
  // The game's files nest structures one deep. The limit keeps a damaged file
  // from exhausting the stack.
  if (depth >= 8) throw FormatError("spui: structures are nested too deep");
  structs.unknown = in.u32();
  if (count > in.left()) throw FormatError("spui: the file ends early");
  structs.items.resize(count);
  for (SpuiStruct& item : structs.items) {
    const std::uint16_t properties = in.u16();
    if (properties > 0x7FFF) throw FormatError("spui: a structure has a negative property count");
    item.properties = get_properties(in, properties, depth + 1);
  }
}

template <typename T>
void put_values(Bytes& out, const std::vector<T>& values) {
  for (const auto& value : values) put(out, static_cast<T>(value));
}
void put_values(Bytes& out, const SpuiStructs& structs) {
  put_little(out, 4, structs.unknown);
  for (const SpuiStruct& item : structs.items) {
    put_little(out, 2, fits(item.properties.size(), 0x7FFF, "properties in a structure"));
    put_properties(out, item.properties);
  }
}

std::size_t value_count(const SpuiValues& values) {
  return std::visit(
      [](const auto& v) -> std::size_t {
        if constexpr (requires { v.items; }) return v.items.size();
        else return v.size();
      },
      values);
}

template <std::size_t... I>
bool emplace_by_type(SpuiValues& values, SpuiType type, std::index_sequence<I...>) {
  return ((kTypes[I] == type && (values.emplace<I>(), true)) || ...);
}

std::vector<SpuiProperty> get_properties(Reader& in, std::size_t count, int depth) {
  // The shortest property is its ID, type and count.
  if (count > in.left() / 8) throw FormatError("spui: the file ends early");
  std::vector<SpuiProperty> properties(count);
  for (SpuiProperty& property : properties) {
    property.id = in.u32();
    const auto type = static_cast<SpuiType>(in.u16());
    const std::uint16_t values = in.u16();
    if (!emplace_by_type(property.values, type, std::make_index_sequence<std::size(kTypes)>{})) {
      throw FormatError("spui: a property has a type this reader does not know");
    }
    std::visit([&](auto& v) { get_values(in, v, values, depth); }, property.values);
  }
  return properties;
}

void put_properties(Bytes& out, const std::vector<SpuiProperty>& properties) {
  for (const SpuiProperty& property : properties) {
    put_little(out, 4, property.id);
    put_little(out, 2, static_cast<std::uint16_t>(property.type()));
    put_little(out, 2, fits(value_count(property.values), 0xFFFF, "values in a property"));
    std::visit([&](const auto& v) { put_values(out, v); }, property.values);
  }
}

}  // namespace

SpuiType SpuiProperty::type() const { return kTypes[values.index()]; }

std::ptrdiff_t SpuiFile::object_index(SpuiReference reference) const {
  const std::size_t before = images.size() + atlases.size() + hit_masks.size();
  if (reference.index < 0 || static_cast<std::size_t>(reference.index) < before) return -1;
  const std::size_t index = static_cast<std::size_t>(reference.index) - before;
  return index < objects.size() ? static_cast<std::ptrdiff_t>(index) : -1;
}

SpuiFile read_spui(std::span<const std::uint8_t> bytes) {
  Reader in(bytes);
  if (in.u32() != kMagic) throw FormatError("spui: the file does not start with the SPUI mark");
  if (in.u16() != kSpuiVersion) throw FormatError("spui: only version 3 is supported");
  const std::size_t images = in.u16(), atlases = in.u16(), hit_masks = in.u16(), objects = in.u16();
  if (images + atlases + hit_masks + objects > 0xFFFF) throw FormatError("spui: the counts are too large to index");
  // Twelve bytes a key, thirteen at least a hit mask, four a class ID.
  if (12 * (images + atlases) + 13 * hit_masks + 4 * objects > in.left()) throw FormatError("spui: the file ends early");

  SpuiFile file;
  file.images.resize(images);
  for (SpuiKey& key : file.images) get(in, key);
  file.atlases.resize(atlases);
  for (SpuiKey& key : file.atlases) get(in, key);
  file.hit_masks.resize(hit_masks);
  for (SpuiHitMask& mask : file.hit_masks) {
    // Zero here means a resource key follows instead; no file in the game does that.
    if (in.little(1) != 1) throw FormatError("spui: a hit mask is not stored as run lengths");
    mask.width = in.u32();
    mask.height = in.u32();
    const std::uint32_t runs = in.u32();
    if (runs > in.left() / 2) throw FormatError("spui: the file ends early");
    mask.runs.resize(runs);
    for (std::uint16_t& run : mask.runs) run = in.u16();
  }
  file.objects.resize(objects);
  for (SpuiObject& object : file.objects) object.class_id = in.u32();

  const std::size_t first = images + atlases + hit_masks;
  for (std::size_t i = 0; i < objects; ++i) {
    if (in.u16() != kBlockMagic) throw FormatError("spui: an object does not start with its mark");
    if (in.u16() != first + i) throw FormatError("spui: the objects' properties are out of order or missing");
    const std::uint16_t count = in.u16();
    file.objects[i].root = (count & kRootFlag) != 0;
    file.objects[i].properties = get_properties(in, count & ~kRootFlag, 0);
  }
  if (in.u16() != kBlockMagic || in.u16() != kNoMoreBlocks || in.u32() != kEndMagic) {
    throw FormatError("spui: the end mark is missing");
  }
  if (in.left() != 0) throw FormatError("spui: there are bytes after the end mark");
  return file;
}

std::vector<std::uint8_t> write_spui(const SpuiFile& file) {
  const std::size_t first = file.images.size() + file.atlases.size() + file.hit_masks.size();
  fits(first + file.objects.size(), 0xFFFF, "images, atlases, hit masks and objects");
  Bytes out;
  put_little(out, 4, kMagic);
  put_little(out, 2, kSpuiVersion);
  put_little(out, 2, static_cast<std::uint32_t>(file.images.size()));
  put_little(out, 2, static_cast<std::uint32_t>(file.atlases.size()));
  put_little(out, 2, static_cast<std::uint32_t>(file.hit_masks.size()));
  put_little(out, 2, static_cast<std::uint32_t>(file.objects.size()));
  for (const SpuiKey& key : file.images) put(out, key);
  for (const SpuiKey& key : file.atlases) put(out, key);
  for (const SpuiHitMask& mask : file.hit_masks) {
    out.push_back(1);
    put_little(out, 4, mask.width);
    put_little(out, 4, mask.height);
    put_little(out, 4, fits(mask.runs.size(), 0xFFFFFFFFu, "runs in a hit mask"));
    for (const std::uint16_t run : mask.runs) put_little(out, 2, run);
  }
  for (const SpuiObject& object : file.objects) put_little(out, 4, object.class_id);
  for (std::size_t i = 0; i < file.objects.size(); ++i) {
    const SpuiObject& object = file.objects[i];
    put_little(out, 2, kBlockMagic);
    put_little(out, 2, static_cast<std::uint32_t>(first + i));
    put_little(out, 2, fits(object.properties.size(), 0x7FFF, "properties in an object") | (object.root ? kRootFlag : 0u));
    put_properties(out, object.properties);
  }
  put_little(out, 2, kBlockMagic);
  put_little(out, 2, kNoMoreBlocks);
  put_little(out, 4, kEndMagic);
  return out;
}

}  // namespace spode::formats
