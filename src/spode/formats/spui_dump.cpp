#include "spode/formats/spui_dump.hpp"
#include "spode/formats/spui_names.hpp"

#include <charconv>
#include <cstdio>
#include <type_traits>
#include <vector>

namespace spode::formats {
namespace {

std::string hex(std::uint32_t value) {
  char text[11];
  std::snprintf(text, sizeof text, "0x%08x", static_cast<unsigned>(value));
  return text;
}

std::string key(const SpuiKey& key) {
  return "instance " + hex(key.instance) + ", type " + hex(key.type) + ", group " + hex(key.group);
}

// The shortest text that reads back as the same float.
std::string number(float value) {
  char text[32];
  const auto end = std::to_chars(text, text + sizeof text, value).ptr;
  return std::string(text, end);
}

// UTF-16 to UTF-8, with quotes, backslashes and control characters escaped. A
// surrogate without its partner is written as \uXXXX.
std::string quoted(const std::u16string& text) {
  std::string out = "\"";
  for (std::size_t i = 0; i < text.size(); ++i) {
    char32_t c = text[i];
    const bool high = c >= 0xD800 && c < 0xDC00;
    if (high && i + 1 < text.size() && text[i + 1] >= 0xDC00 && text[i + 1] < 0xE000) {
      c = 0x10000 + ((c - 0xD800) << 10) + (text[++i] - 0xDC00);
    } else if (c < 0x20 || (c >= 0xD800 && c < 0xE000)) {
      char escape[8];
      std::snprintf(escape, sizeof escape, "\\u%04x", static_cast<unsigned>(c));
      out += escape;
      continue;
    }
    if (c == '"' || c == '\\') out += '\\';
    if (c < 0x80) {
      out += static_cast<char>(c);
    } else if (c < 0x800) {
      out += {static_cast<char>(0xC0 | (c >> 6)), static_cast<char>(0x80 | (c & 0x3F))};
    } else if (c < 0x10000) {
      out += {static_cast<char>(0xE0 | (c >> 12)), static_cast<char>(0x80 | ((c >> 6) & 0x3F)),
              static_cast<char>(0x80 | (c & 0x3F))};
    } else {
      out += {static_cast<char>(0xF0 | (c >> 18)), static_cast<char>(0x80 | ((c >> 12) & 0x3F)),
              static_cast<char>(0x80 | ((c >> 6) & 0x3F)), static_cast<char>(0x80 | (c & 0x3F))};
    }
  }
  return out + '"';
}

const char* type_name(SpuiType type) {
  switch (type) {
    case SpuiType::Bool: return "bool";
    case SpuiType::Int8: return "int8";
    case SpuiType::Int32: return "int32";
    case SpuiType::UInt8: return "uint8";
    case SpuiType::UInt32: return "uint32";
    case SpuiType::Float: return "float";
    case SpuiType::Point: return "point";
    case SpuiType::Rect: return "rect";
    case SpuiType::Vector2: return "vector2";
    case SpuiType::Text: return "text";
    case SpuiType::Reference: return "reference";
    case SpuiType::Struct: return "struct";
  }
  return "?";
}

std::string value(bool v) { return v ? "true" : "false"; }
std::string value(std::int8_t v) { return std::to_string(v); }
std::string value(std::int32_t v) { return std::to_string(v); }
std::string value(std::uint8_t v) { return std::to_string(v); }
std::string value(std::uint32_t v) { return hex(v); }
std::string value(float v) { return number(v); }
std::string value(const SpuiText& v) {
  return v.localized ? "looked up in table " + hex(v.table) + ", instance " + hex(v.instance) : quoted(v.text);
}
template <typename T, std::size_t N>
std::string value(const std::array<T, N>& v) {
  std::string out = "(";
  for (std::size_t i = 0; i < N; ++i) out += (i == 0 ? "" : ", ") + value(v[i]);
  return out + ")";
}

// The game's trees are a dozen or so levels deep. Past this, an object is left
// for the list at the end, so that a long chain cannot exhaust the stack.
constexpr int kDeepest = 200;

class Dumper {
 public:
  explicit Dumper(const SpuiFile& file) : file_(file), shown_(file.objects.size(), false) {}

  std::string run() {
    out_ += "images: " + std::to_string(file_.images.size()) + ", atlases: " + std::to_string(file_.atlases.size()) +
            ", hit masks: " + std::to_string(file_.hit_masks.size()) + ", objects: " +
            std::to_string(file_.objects.size()) + "\n";
    for (std::size_t i = 0; i < file_.images.size(); ++i) line(0, "image " + std::to_string(i) + ": " + key(file_.images[i]));
    for (std::size_t i = 0; i < file_.atlases.size(); ++i) line(0, "atlas " + std::to_string(i) + ": " + key(file_.atlases[i]));
    for (std::size_t i = 0; i < file_.hit_masks.size(); ++i) line(0, "hit mask " + std::to_string(i) + ": " + mask(i));
    for (std::size_t i = 0; i < file_.objects.size(); ++i) {
      if (file_.objects[i].root && !shown_[i]) object(0, i, "");
    }
    for (std::size_t i = 0; i < file_.objects.size(); ++i) {
      if (!shown_[i]) object(0, i, "apart from the roots' trees: ");
    }
    return std::move(out_);
  }

 private:
  void line(int depth, const std::string& text) { out_ += std::string(2 * static_cast<std::size_t>(depth), ' ') + text + "\n"; }

  std::string mask(std::size_t i) const {
    const SpuiHitMask& m = file_.hit_masks[i];
    return std::to_string(m.width) + " by " + std::to_string(m.height) + ", " + std::to_string(m.runs.size()) + " runs";
  }

  void object(int depth, std::size_t index, const std::string& prefix) {
    shown_[index] = true;
    const SpuiObject& o = file_.objects[index];
    const int named = spui_find_class(o.class_id);
    line(depth, prefix + (o.root ? "root object " : "object ") + std::to_string(index) + ": " +
                    (named < 0 ? "class " + hex(o.class_id) : std::string(spui_class_name(named))));
    properties(depth + 1, o.properties, named);
  }

  // `named` is the class whose properties these are, if it is known by name.
  void properties(int depth, const std::vector<SpuiProperty>& list, int named) {
    for (const SpuiProperty& p : list) {
      const SpuiPropertyName name = spui_find_property(named, p.id);
      std::visit([&](const auto& v) { property(depth, p, name, v); }, p.values);
    }
  }

  // A property is shown by name if its class has one for it, otherwise by ID.
  std::string head(const SpuiProperty& p, const SpuiPropertyName& name, std::size_t count) const {
    std::string out = (name.name != nullptr ? std::string(name.name) : hex(p.id)) + " " + type_name(p.type());
    if (count != 1) out += "[" + std::to_string(count) + "]";
    return out;
  }

  // Plain values go on the property's line.
  template <typename T>
  void property(int depth, const SpuiProperty& p, const SpuiPropertyName& name, const std::vector<T>& values) {
    std::string out = head(p, name, values.size()) + " =";
    for (std::size_t i = 0; i < values.size(); ++i) out += (i == 0 ? " " : ", ") + value(static_cast<T>(values[i]));
    line(depth, out);
  }

  // A reference to nothing or to an image, atlas or hit mask is one line; an
  // object is written out beneath, once.
  void property(int depth, const SpuiProperty& p, const SpuiPropertyName& name,
                const std::vector<SpuiReference>& values) {
    line(depth, head(p, name, values.size()) + " =");
    for (const SpuiReference reference : values) {
      const std::ptrdiff_t at = file_.object_index(reference);
      if (at >= 0 && !shown_[static_cast<std::size_t>(at)] && depth < kDeepest) {
        object(depth + 1, static_cast<std::size_t>(at), "");
      } else {
        line(depth + 1, target(reference));
      }
    }
  }

  void property(int depth, const SpuiProperty& p, const SpuiPropertyName& name, const SpuiStructs& structs) {
    line(depth, head(p, name, structs.items.size()) + " = (unknown field " + hex(structs.unknown) + ")");
    for (std::size_t i = 0; i < structs.items.size(); ++i) {
      line(depth + 1, "struct " + std::to_string(i) + ":");
      properties(depth + 2, structs.items[i].properties, name.struct_class);
    }
  }

  std::string target(SpuiReference reference) const {
    if (reference.index == -1) return "nothing";
    std::size_t i = static_cast<std::size_t>(static_cast<std::uint16_t>(reference.index));
    if (reference.index >= 0) {
      if (i < file_.images.size()) return "image " + std::to_string(i);
      i -= file_.images.size();
      if (i < file_.atlases.size()) return "atlas " + std::to_string(i);
      i -= file_.atlases.size();
      if (i < file_.hit_masks.size()) return "hit mask " + std::to_string(i);
      i -= file_.hit_masks.size();
      if (i < file_.objects.size()) return "see object " + std::to_string(i);
    }
    return "outside the file (index " + std::to_string(reference.index) + ")";
  }

  const SpuiFile& file_;
  std::vector<bool> shown_;
  std::string out_;
};

}  // namespace

std::string dump_spui(const SpuiFile& file) { return Dumper(file).run(); }

}  // namespace spode::formats
