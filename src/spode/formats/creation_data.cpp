#include "spode/formats/creation_data.hpp"

#include <algorithm>
#include <stdexcept>
#include <string_view>

#include "spode/formats/format_error.hpp"

namespace spode::formats {
namespace {

constexpr std::string_view kMagic = "spore";
constexpr std::string_view kDigits = "0123456789abcdef";

bool is_ascii(std::string_view text) {
  return std::all_of(text.begin(), text.end(), [](char c) { return static_cast<unsigned char>(c) < 0x80; });
}

class Reader {
 public:
  explicit Reader(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}
  std::string_view take(std::size_t count) {
    if (count > bytes_.size() - at_) throw FormatError("creation data: the header is cut short");
    at_ += count;
    return {reinterpret_cast<const char*>(bytes_.data()) + at_ - count, count};
  }
  std::uint64_t number(std::size_t digits) {
    std::uint64_t value = 0;
    for (const char c : take(digits)) {
      const std::size_t digit = kDigits.find(c);
      if (digit == std::string_view::npos) throw FormatError("creation data: a number is not lowercase hexadecimal");
      value = value << 4 | digit;
    }
    return value;
  }
  std::string text(std::size_t length_digits) {
    const std::string_view value = take(static_cast<std::size_t>(number(length_digits)));
    if (!is_ascii(value)) throw FormatError("creation data: strings outside ASCII are not supported");
    return std::string(value);
  }
  std::span<const std::uint8_t> rest() const { return bytes_.subspan(at_); }

 private:
  std::span<const std::uint8_t> bytes_;
  std::size_t at_ = 0;
};

void put_number(std::string& out, std::size_t digits, std::uint64_t value) {
  for (std::size_t i = digits; i-- > 0;) out.push_back(kDigits[(value >> (4 * i)) & 0xF]);
}

void put_text(std::string& out, std::size_t length_digits, const std::string& text) {
  if (text.size() >= (std::size_t{1} << (4 * length_digits)) || !is_ascii(text)) {
    throw std::invalid_argument("creation data: a string is too long or not ASCII");
  }
  put_number(out, length_digits, text.size());
  out += text;
}

}  // namespace

CreationData read_creation_data(std::span<const std::uint8_t> data) {
  Reader in(data);
  if (in.take(kMagic.size()) != kMagic) throw FormatError("creation data: it does not start with \"spore\"");
  CreationData out;
  CreationHeader& header = out.header;
  header.version = static_cast<std::uint32_t>(in.number(4));
  if (header.version != 5 && header.version != 6) throw FormatError("creation data: only versions 5 and 6 are supported");
  header.key.type = static_cast<std::uint32_t>(in.number(8));
  header.key.group = static_cast<std::uint32_t>(in.number(8));
  header.key.instance = static_cast<std::uint32_t>(in.number(8));
  header.machine_id = static_cast<std::uint32_t>(in.number(8));
  header.asset_id = in.number(16);
  if (header.version == 6) header.parent_id = in.number(16);
  header.time = in.number(16);
  header.author = in.text(2);
  header.author_id = in.number(16);
  header.name = in.text(2);
  header.description = in.text(3);
  header.tags = in.text(2);
  if (in.number(2) != 0) throw FormatError("creation data: a header with trailing numbers is not supported");
  out.model.assign(in.rest().begin(), in.rest().end());
  return out;
}

std::vector<std::uint8_t> write_creation_data(const CreationData& data) {
  const CreationHeader& header = data.header;
  if (header.version != 5 && header.version != 6) throw std::invalid_argument("creation data: the version must be 5 or 6");
  if (header.parent_id.has_value() != (header.version == 6)) {
    throw std::invalid_argument("creation data: a parent ID goes with version 6 and only with it");
  }
  std::string text(kMagic);
  put_number(text, 4, header.version);
  put_number(text, 8, header.key.type);
  put_number(text, 8, header.key.group);
  put_number(text, 8, header.key.instance);
  put_number(text, 8, header.machine_id);
  put_number(text, 16, header.asset_id);
  if (header.parent_id) put_number(text, 16, *header.parent_id);
  put_number(text, 16, header.time);
  put_text(text, 2, header.author);
  put_number(text, 16, header.author_id);
  put_text(text, 2, header.name);
  put_text(text, 3, header.description);
  put_text(text, 2, header.tags);
  put_number(text, 2, 0);
  std::vector<std::uint8_t> out(text.begin(), text.end());
  out.insert(out.end(), data.model.begin(), data.model.end());
  return out;
}

}  // namespace spode::formats
