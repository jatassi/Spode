#include "spode/formats/adventure_model.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <stdexcept>

#include "spode/formats/format_error.hpp"

namespace spode::formats {
namespace {

constexpr std::array<std::uint8_t, 8> kStart = {0xF9, 0xD4, 0x23, 0xB5, 0x11, 0x00, 0x00, 0x00};
constexpr std::uint32_t kPackageMarker = 0x11;
constexpr std::array<std::uint8_t, 4> kPackageMagic = {'D', 'B', 'P', 'F'};

bool starts_with(std::span<const std::uint8_t> data, std::span<const std::uint8_t> start) {
  return data.size() >= start.size() && std::equal(start.begin(), start.end(), data.begin());
}

std::uint32_t little(std::span<const std::uint8_t> data) {
  return std::uint32_t{data[0]} | std::uint32_t{data[1]} << 8 | std::uint32_t{data[2]} << 16 | std::uint32_t{data[3]} << 24;
}

void put_little(std::vector<std::uint8_t>& out, std::uint32_t value) {
  for (int shift = 0; shift < 32; shift += 8) out.push_back(static_cast<std::uint8_t>(value >> shift));
}

}  // namespace

AdventureModel read_adventure_model(std::span<const std::uint8_t> data) {
  if (!starts_with(data, kStart)) throw FormatError("adventure model: it does not start with the expected eight bytes");
  AdventureModel model;
  std::size_t prop_size = 0;
  model.properties = read_prop_prefix(data.subspan(kStart.size()), prop_size);
  const std::span<const std::uint8_t> rest = data.subspan(kStart.size() + prop_size);
  if (rest.size() < 8) throw FormatError("adventure model: it ends after the properties");
  if (little(rest) != kPackageMarker) throw FormatError("adventure model: the properties are not followed by 0x11");
  if (little(rest.subspan(4)) != rest.size() - 8) throw FormatError("adventure model: the package's size is wrong");
  if (!starts_with(rest.subspan(8), kPackageMagic)) throw FormatError("adventure model: the package is not a DBPF package");
  model.package.assign(rest.begin() + 8, rest.end());
  return model;
}

std::vector<std::uint8_t> write_adventure_model(const AdventureModel& model) {
  if (!starts_with(model.package, kPackageMagic)) throw std::invalid_argument("adventure model: the package is not a DBPF package");
  if (model.package.size() > std::numeric_limits<std::uint32_t>::max()) throw std::length_error("adventure model: the package is too large");
  std::vector<std::uint8_t> out(kStart.begin(), kStart.end());
  const std::vector<std::uint8_t> properties = write_prop(model.properties);
  out.insert(out.end(), properties.begin(), properties.end());
  put_little(out, kPackageMarker);
  put_little(out, static_cast<std::uint32_t>(model.package.size()));
  out.insert(out.end(), model.package.begin(), model.package.end());
  return out;
}

}  // namespace spode::formats
