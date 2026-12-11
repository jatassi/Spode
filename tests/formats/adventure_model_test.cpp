#include "spode/formats/adventure_model.hpp"

#include <array>
#include <cstdint>
#include <initializer_list>
#include <stdexcept>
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

// The parts of a hand-assembled model: the first eight bytes, a PROP file with an Int32 of 7 and a
// type 0 property, the 0x11, the package's size, and a stand-in for the package.
const Bytes kStart = {0xF9, 0xD4, 0x23, 0xB5, 0x11, 0, 0, 0};
const Bytes kSlot = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
const Bytes kProperties = join({{0, 0, 0, 2}, {0, 0, 0, 1, 0, 0x09, 0, 0, 0, 0, 0, 7}, {0x04, 0x05, 0x39, 0xD4, 0, 0, 0, 0}, kSlot});
const Bytes kMarker = {0x11, 0, 0, 0};
const Bytes kPackage = {'D', 'B', 'P', 'F', 3, 0, 0, 0, 0xAA};
const Bytes kSize = {9, 0, 0, 0};

void test_read_and_write() {
  const Bytes data = join({kStart, kProperties, kMarker, kSize, kPackage});
  const AdventureModel model = read_adventure_model(data);
  CHECK(model.properties == read_prop(kProperties));
  CHECK(model.properties.properties.size() == 2 && model.properties.properties.at(1).type == PropType::Unknown0);
  CHECK(model.package == kPackage);
  CHECK(write_adventure_model(model) == data);

  // The size follows the package.
  AdventureModel larger = model;
  larger.package.resize(0x1234, 0x55);
  const Bytes written = write_adventure_model(larger);
  CHECK(written.size() == data.size() - kPackage.size() + 0x1234);
  CHECK(written.at(kStart.size() + kProperties.size() + 4) == 0x34 && written.at(kStart.size() + kProperties.size() + 5) == 0x12);
  CHECK(read_adventure_model(written) == larger);
}

void test_read_rejects_other_layouts() {
  CHECK_THROWS(read_adventure_model(Bytes{}), FormatError);
  CHECK_THROWS(read_adventure_model(kStart), FormatError);  // no PROP file
  CHECK_THROWS(read_adventure_model(join({{0xF9, 0xD4, 0x23, 0xB5, 0x12, 0, 0, 0}, kProperties, kMarker, kSize, kPackage})), FormatError);
  CHECK_THROWS(read_adventure_model(join({kStart, kProperties})), FormatError);  // nothing after the properties
  CHECK_THROWS(read_adventure_model(join({kStart, kProperties, kMarker, {0, 0, 0}})), FormatError);
  CHECK_THROWS(read_adventure_model(join({kStart, kProperties, {0x10, 0, 0, 0}, kSize, kPackage})), FormatError);
  CHECK_THROWS(read_adventure_model(join({kStart, kProperties, kMarker, {8, 0, 0, 0}, kPackage})), FormatError);  // size too small
  CHECK_THROWS(read_adventure_model(join({kStart, kProperties, kMarker, {10, 0, 0, 0}, kPackage})), FormatError);  // too large
  CHECK_THROWS(read_adventure_model(join({kStart, kProperties, kMarker, {0, 0, 0, 0}})), FormatError);  // no package
  CHECK_THROWS(read_adventure_model(join({kStart, kProperties, kMarker, kSize, {'D', 'B', 'P', 'X', 3, 0, 0, 0, 0xAA}})), FormatError);
  // A property the PROP reader refuses: a type no file uses.
  const Bytes bad = join({{0, 0, 0, 1}, {0, 0, 0, 1, 0, 0x0E, 0, 0, 0, 0, 0, 7}});
  CHECK_THROWS(read_adventure_model(join({kStart, bad, kMarker, kSize, kPackage})), FormatError);
}

void test_write_rejects_unrepresentable_models() {
  AdventureModel model = read_adventure_model(join({kStart, kProperties, kMarker, kSize, kPackage}));
  AdventureModel no_package = model;
  no_package.package = {'D', 'B', 'P'};
  CHECK_THROWS(write_adventure_model(no_package), std::invalid_argument);
  model.properties.properties.at(0).values = std::vector<bool>{true};  // the wrong kind of value for Int32
  CHECK_THROWS(write_adventure_model(model), std::invalid_argument);
}

}  // namespace

int main() {
  test_read_and_write();
  test_read_rejects_other_layouts();
  test_write_rejects_unrepresentable_models();
  return check_result();
}
