#include "spode/formats/spore_model.hpp"

#include <algorithm>
#include <charconv>
#include <stdexcept>
#include <string_view>
#include <system_error>

#include "spode/formats/format_error.hpp"

namespace spode::formats {
namespace {

constexpr std::string_view kDigits = "0123456789";
constexpr std::string_view kHexDigits = "0123456789abcdef";
// Line breaks with the indentation of each nesting depth, as the game writes them.
constexpr std::string_view kLine1 = "\r\n  ", kLine2 = "\r\n    ", kLine3 = "\r\n      ", kLine4 = "\r\n        ",
                           kLine5 = "\r\n          ";

bool all_digits(std::string_view text) { return !text.empty() && text.find_first_not_of(kDigits) == std::string_view::npos; }

// True if the text has the form ModelNumber describes and converts to a float.
bool is_number(std::string_view text) {
  std::string_view rest = text;
  if (rest.starts_with('-')) rest.remove_prefix(1);
  if (const std::size_t e = rest.find('e'); e != std::string_view::npos) {
    if (rest.substr(e, 2) != "e-" || !all_digits(rest.substr(e + 2))) return false;
    rest = rest.substr(0, e);
  }
  if (const std::size_t dot = rest.find('.'); dot != std::string_view::npos) {
    if (!all_digits(rest.substr(dot + 1))) return false;
    rest = rest.substr(0, dot);
  }
  float value = 0;
  return all_digits(rest) && std::from_chars(text.data(), text.data() + text.size(), value).ec == std::errc();
}

class Reader {
 public:
  explicit Reader(std::span<const std::uint8_t> bytes) : text_(reinterpret_cast<const char*>(bytes.data()), bytes.size()) {}
  // Consumes `literal` if the text continues with it.
  bool accept(std::string_view literal) {
    if (!text_.substr(at_).starts_with(literal)) return false;
    at_ += literal.size();
    return true;
  }
  void expect(std::string_view literal) {
    if (accept(literal)) return;
    while (literal.starts_with('\r') || literal.starts_with('\n')) literal.remove_prefix(1);
    fail("the text does not continue with \"" + std::string(literal) + "\"");
  }
  void open(std::string_view line, std::string_view name) { expect(line), expect("<"), expect(name), expect(">"); }
  void close(std::string_view name) { expect("</"), expect(name), expect(">"); }
  bool at_end() const { return at_ == text_.size(); }

  // The text up to the next character of `stops`, which is left unread.
  std::string_view until(std::string_view stops) {
    const std::size_t end = std::min(text_.find_first_of(stops, at_), text_.size());
    const std::string_view value = text_.substr(at_, end - at_);
    at_ = end;
    return value;
  }
  // A decimal number without a sign or leading zeros.
  std::uint32_t integer() {
    const std::string_view text = until("<\"");
    std::uint32_t value = 0;
    if (!all_digits(text) || (text.size() > 1 && text[0] == '0') ||
        std::from_chars(text.data(), text.data() + text.size(), value).ec != std::errc()) {
      fail("\"" + std::string(text) + "\" is not a decimal number that fits 32 bits");
    }
    return value;
  }
  // "0x" and eight lowercase hexadecimal digits.
  std::uint32_t hex() {
    expect("0x");
    std::uint32_t value = 0;
    for (int i = 0; i < 8; ++i) {
      const std::size_t digit = at_ < text_.size() ? kHexDigits.find(text_[at_]) : std::string_view::npos;
      if (digit == std::string_view::npos) fail("a hexadecimal number does not have eight lowercase digits");
      value = value << 4 | static_cast<std::uint32_t>(digit);
      ++at_;
    }
    return value;
  }
  ModelNumber number() {
    const std::string_view text = until("<,");
    if (!is_number(text)) fail("\"" + std::string(text) + "\" is not a number in a known form");
    return {std::string(text)};
  }
  ModelVector vector() {
    ModelVector value;
    value[0] = number(), expect(","), value[1] = number(), expect(","), value[2] = number();
    return value;
  }

  // The elements <name>...</name> of each kind, each on a line of its own.
  std::uint32_t integer(std::string_view line, std::string_view name) { return open(line, name), closed(integer(), name); }
  std::uint32_t hex(std::string_view line, std::string_view name) { return open(line, name), closed(hex(), name); }
  ModelNumber number(std::string_view line, std::string_view name) { return open(line, name), closed(number(), name); }
  ModelVector vector(std::string_view line, std::string_view name) { return open(line, name), closed(vector(), name); }
  // A matrix element holding three rows named `row_prefix` + "row0" to "row2".
  ModelMatrix matrix(std::string_view name, std::string_view row_prefix) {
    ModelMatrix value;
    open(kLine4, name);
    for (std::size_t i = 0; i < 3; ++i) value[i] = vector(kLine5, std::string(row_prefix) + "row" + std::string(1, kDigits[i]));
    expect(kLine4), close(name);
    return value;
  }
  // The opening tag of a list with a count attribute. Returns the count.
  std::uint32_t list(std::string_view name) {
    expect(name), expect(" count=\"");
    const std::uint32_t count = integer();
    if (count == 0) fail("a list with a count of 0 is not supported");
    // An item takes at least 20 bytes.
    if (count > (text_.size() - at_) / 20) fail("a list declares more items than the text holds");
    expect("\">");
    return count;
  }

 private:
  template <typename T>
  T closed(T value, std::string_view name) {
    close(name);
    return value;
  }
  [[noreturn]] void fail(const std::string& what) const {
    throw FormatError("spore model: at byte " + std::to_string(at_) + ", " + what);
  }

  std::string_view text_;
  std::size_t at_ = 0;
};

ModelBlock read_block(Reader& in) {
  ModelBlock block;
  in.open(kLine3, "blockid");
  block.group = in.hex(), in.expect(", "), block.instance = in.hex();
  in.close("blockid");
  in.open(kLine3, "transform");
  if (in.accept("\r\n        <limbtype>")) {
    block.limb.emplace();
    block.limb->type = in.integer(), in.close("limbtype");
    block.limb->muscle_scale = in.number(kLine4, "musclescale");
  }
  if (in.accept("\r\n        <basemusclescale>")) block.base_muscle_scale = in.number(), in.close("basemusclescale");
  block.scale = in.number(kLine4, "scale");
  block.position = in.vector(kLine4, "position");
  block.triangle_direction = in.vector(kLine4, "triangledirection");
  block.triangle_pick_origin = in.vector(kLine4, "trianglepickorigin");
  block.orientation = in.matrix("orientation", "");
  if (in.accept("\r\n        <userorientation>\r\n          <userorientation_row0>")) {
    block.user_orientation.emplace();
    (*block.user_orientation)[0] = in.vector(), in.close("userorientation_row0");
    (*block.user_orientation)[1] = in.vector(kLine5, "userorientation_row1");
    (*block.user_orientation)[2] = in.vector(kLine5, "userorientation_row2");
    in.expect(kLine4), in.close("userorientation");
  }
  in.expect(kLine3), in.close("transform");
  in.open(kLine3, "snapped");
  block.snapped = in.accept("true");
  if (!block.snapped) in.expect("false");
  in.close("snapped");
  if (in.accept("\r\n      <paintlist")) {
    // Lists grow as their items are read, so a count costs no memory until the text backs it.
    for (std::uint32_t left = in.list(""); left > 0; --left) {
      ModelPaint& paint = block.paints.emplace_back();
      in.open(kLine4, "paint");
      paint.region = in.hex(kLine5, "paintregion");
      paint.id = in.hex(kLine5, "paintid");
      paint.color1 = in.vector(kLine5, "color1");
      paint.color2 = in.vector(kLine5, "color2");
      in.expect(kLine4), in.close("paint");
    }
    in.expect(kLine3), in.close("paintlist");
  }
  if (in.accept("\r\n      <childlist")) {
    for (std::uint32_t left = in.list(""); left > 0; --left) block.children.push_back(in.integer(kLine4, "childid"));
    in.expect(kLine3), in.close("childlist");
  }
  if (in.accept("\r\n      <symmetric>")) block.symmetric = in.integer(), in.close("symmetric");
  if (in.accept("\r\n      <handles")) {
    for (std::uint32_t left = in.list(""); left > 0; --left) {
      ModelHandle& handle = block.handles.emplace_back();
      in.expect(kLine4), in.expect("<weight channel=\"");
      handle.channel = in.hex(), in.expect("\">");
      handle.weight = in.number(), in.close("weight");
    }
    in.expect(kLine3), in.close("handles");
  }
  return block;
}

}  // namespace

float ModelNumber::value() const {
  float value = 0;
  if (!is_number(text)) throw std::invalid_argument("spore model: \"" + text + "\" is not a number in a known form");
  std::from_chars(text.data(), text.data() + text.size(), value);
  return value;
}

SporeModel read_spore_model(std::span<const std::uint8_t> xml) {
  Reader in(xml);
  SporeModel model;
  in.expect("<?xml version=\"1.0\" encoding=\"UTF-8\"?><sporemodel>");
  model.format_version = in.integer(kLine1, "formatversion");
  if (model.format_version != 16) throw FormatError("spore model: only format version 16 is supported");
  in.open(kLine1, "properties");
  model.model_type = in.hex(kLine2, "modeltype");
  if (in.accept("\r\n    <skineffect1>")) {
    ModelSkin& skin = model.skin.emplace();
    skin.effects[0] = in.hex(), in.close("skineffect1");
    skin.effects[1] = in.hex(kLine2, "skineffect2"), skin.effects[2] = in.hex(kLine2, "skineffect3");
    for (std::size_t i = 0; i < 3; ++i) skin.seeds[i] = in.integer(kLine2, "skineffectseed" + std::to_string(i + 1));
    for (std::size_t i = 0; i < 3; ++i) skin.colors[i] = in.vector(kLine2, "skincolor" + std::to_string(i + 1));
  }
  if (in.accept("\r\n    <requiredpack>")) model.required_pack = in.hex(), in.close("requiredpack");
  model.zcorp_score = in.integer(kLine2, "zcorpscore");
  in.expect(kLine1), in.close("properties");
  in.expect(kLine1), in.expect("<");
  for (std::uint32_t left = in.list("blocks"); left > 0; --left) {
    in.open(kLine2, "blockref");
    model.blocks.push_back(read_block(in));
    in.expect(kLine2), in.close("blockref");
  }
  in.expect("\r\n  </blocks></sporemodel>");
  if (!in.at_end()) throw FormatError("spore model: there is text after the model");
  return model;
}

}  // namespace spode::formats
