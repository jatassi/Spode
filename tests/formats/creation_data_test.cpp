#include "spode/formats/creation_data.hpp"

#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "check.hpp"
#include "spode/formats/format_error.hpp"

using namespace spode::formats;
using Bytes = std::vector<std::uint8_t>;

namespace {

Bytes bytes(std::string_view text) { return Bytes(text.begin(), text.end()); }

// Hand-written data, field by field: magic, version, type, group, instance, machine ID, asset ID,
// (parent ID,) time, author, author ID, name, description, tags, the zero count, model.
const std::string kVersion5 = std::string("spore") + "0005" + "2b978c46" + "40626200" + "0653ab01" + "0e06ab84" +
                              "ffffffffffffffff" + "0000000e12345678" + "05" + "maxis" + "00000000000000ff" + "04" +
                              "Blob" + "00b" + "A test blob" + "09" + "blob,test" + "00" + "<sporemodel/>";
const std::string kVersion6 = std::string("spore") + "0006" + "366a930d" + "408a0000" + "00000001" + "00000000" +
                              "0123456789abcdef" + "fedcba9876543210" + "0000000000000000" + "00" + "0000000000000000" +
                              "00" + "000" + "00" + "00";

void test_read_and_write() {
  const CreationData five = read_creation_data(bytes(kVersion5));
  const CreationHeader& h = five.header;
  CHECK(h.version == 5 && h.key.type == 0x2B978C46 && h.key.group == 0x40626200 && h.key.instance == 0x0653AB01);
  CHECK(h.machine_id == 0x0E06AB84 && h.asset_id == ~std::uint64_t{0} && !h.parent_id && h.time == 0x0000000E12345678u);
  CHECK(h.author == "maxis" && h.author_id == 0xFF && h.name == "Blob" && h.description == "A test blob" && h.tags == "blob,test");
  CHECK(five.model == bytes("<sporemodel/>"));
  CHECK(write_creation_data(five) == bytes(kVersion5));

  // Version 6 has a parent ID after the asset ID; strings and the model may be empty.
  const CreationData six = read_creation_data(bytes(kVersion6));
  CHECK(six.header.version == 6 && six.header.asset_id == 0x0123456789ABCDEFu && six.header.parent_id == 0xFEDCBA9876543210u);
  CHECK(six.header.time == 0 && six.header.author.empty() && six.header.description.empty() && six.model.empty());
  CHECK(write_creation_data(six) == bytes(kVersion6));

  // The model is kept as it is, whatever its bytes.
  CreationData binary = six;
  binary.model = {0x00, 0xFF, 0x80, '<'};
  CHECK(read_creation_data(write_creation_data(binary)) == binary);

  // Strings of the greatest lengths their length fields allow.
  CreationData longest = five;
  longest.header.name.assign(0xFF, 'n');
  longest.header.description.assign(0xFFF, 'd');
  CHECK(read_creation_data(write_creation_data(longest)) == longest);
}

void test_read_rejects_unsupported_data() {
  const auto with = [](std::string text, std::size_t at, std::string_view replacement) {
    text.replace(at, replacement.size(), replacement);
    return bytes(text);
  };
  CHECK_THROWS(read_creation_data(Bytes{}), FormatError);
  CHECK_THROWS(read_creation_data(with(kVersion5, 0, "Spore")), FormatError);
  CHECK_THROWS(read_creation_data(with(kVersion5, 5, "0004")), FormatError);
  CHECK_THROWS(read_creation_data(with(kVersion5, 5, "0007")), FormatError);
  CHECK_THROWS(read_creation_data(with(kVersion5, 9, "2B978C46")), FormatError);  // uppercase digits
  CHECK_THROWS(read_creation_data(with(kVersion5, 9, "2b978c4g")), FormatError);  // not a digit
  CHECK_THROWS(read_creation_data(with(kVersion5, kVersion5.find("05maxis"), "ff")), FormatError);  // author runs past the end
  CHECK_THROWS(read_creation_data(with(kVersion5, kVersion5.find("Blob"), "Bl\xC3\xB6")), FormatError);  // not ASCII
  CHECK_THROWS(read_creation_data(with(kVersion5, kVersion5.find("00<"), "01")), FormatError);  // the count that must be zero
  for (std::size_t length = 0; length < kVersion6.size(); ++length) {  // every cut inside the header
    CHECK_THROWS(read_creation_data(bytes(kVersion6.substr(0, length))), FormatError);
  }
  // Version 5 data read as if it were version 6 does not parse either: the fields no longer line up.
  CHECK_THROWS(read_creation_data(with(kVersion5, 5, "0006")), FormatError);
}

void test_write_rejects_unrepresentable_headers() {
  const CreationData good = read_creation_data(bytes(kVersion5));
  const auto broken = [&](auto change) {
    CreationData data = good;
    change(data.header);
    return data;
  };
  CHECK_THROWS(write_creation_data(broken([](CreationHeader& h) { h.version = 4; })), std::invalid_argument);
  CHECK_THROWS(write_creation_data(broken([](CreationHeader& h) { h.version = 6; })), std::invalid_argument);  // no parent ID
  CHECK_THROWS(write_creation_data(broken([](CreationHeader& h) { h.parent_id = 1; })), std::invalid_argument);  // version 5 with one
  CHECK_THROWS(write_creation_data(broken([](CreationHeader& h) { h.author.assign(0x100, 'a'); })), std::invalid_argument);
  CHECK_THROWS(write_creation_data(broken([](CreationHeader& h) { h.name.assign(0x100, 'a'); })), std::invalid_argument);
  CHECK_THROWS(write_creation_data(broken([](CreationHeader& h) { h.tags.assign(0x100, 'a'); })), std::invalid_argument);
  CHECK_THROWS(write_creation_data(broken([](CreationHeader& h) { h.description.assign(0x1000, 'a'); })), std::invalid_argument);
  CHECK_THROWS(write_creation_data(broken([](CreationHeader& h) { h.name = "Bl\xC3\xB6"; })), std::invalid_argument);
}

}  // namespace

int main() {
  test_read_and_write();
  test_read_rejects_unsupported_data();
  test_write_rejects_unrepresentable_headers();
  return check_result();
}
