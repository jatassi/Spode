#include "spode/formats/rw4.hpp"

#include <algorithm>
#include <bit>
#include <limits>
#include <stdexcept>
#include <unordered_map>
#include <utility>

#include "spode/formats/format_error.hpp"

namespace spode::formats {
namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::uint8_t kMagic[28] = {0x89, 'R', 'W', '4', 'w', '3', '2', 0,   '\r', '\n', 0x1A, '\n', 0, 0x20,
                                     4,    0,   '4', '5', '4', 0,   '0', '0', '0',  0,    0,    0,    0, 0};

// Every file's type list starts with these.
constexpr std::uint32_t kFixedTypes[] = {0, kRw4BaseResource, 0x10031, 0x10032, 0x10010};
constexpr std::uint32_t kBaseResourceTypeIndex = 1;

// The header is 0x98 bytes of fields, then a "manifest" made of four parts.
constexpr std::uint32_t kManifestOffset = 0x98;
constexpr std::uint32_t kManifestFieldsSize = 28;
constexpr std::uint32_t kExternalArenasSize = 36;
constexpr std::uint32_t kSubReferencesHeaderSize = 28;
constexpr std::uint32_t kAtomsSize = 12;
constexpr std::uint32_t kTableRowSize = 24;
// After the sub-references the file leaves this many zero bytes for each of
// them. SporeModder FX notes that the game uses the space once the file is
// loaded.
constexpr std::uint32_t kSubReferenceSpare = 24;

std::uint32_t types_size(const Rw4File& file) {
  return 12 + 4 * static_cast<std::uint32_t>(std::size(kFixedTypes) + file.types.size());
}

// Each listed type's place in the header's type list; the first place if a
// type is listed twice.
std::unordered_map<std::uint32_t, std::uint32_t> type_indexes(const Rw4File& file) {
  std::unordered_map<std::uint32_t, std::uint32_t> indexes;
  for (std::size_t i = 0; i < file.types.size(); ++i) {
    indexes.try_emplace(file.types[i], static_cast<std::uint32_t>(std::size(kFixedTypes) + i));
  }
  return indexes;
}

// Adds up offsets, and throws once they pass what a 32-bit field holds.
class Cursor {
 public:
  std::uint32_t at() const { return static_cast<std::uint32_t>(at_); }
  void align(std::uint32_t alignment) { advance((alignment - at_ % alignment) % alignment); }
  void advance(std::uint64_t count) {
    at_ += count;
    if (at_ > std::numeric_limits<std::uint32_t>::max()) throw std::invalid_argument("rw4: the file would pass 4 GB");
  }

 private:
  std::uint64_t at_ = 0;
};

void put32(Bytes& out, std::size_t at, std::uint32_t value) {
  for (int i = 0; i < 4; ++i) out[at + i] = static_cast<std::uint8_t>(value >> (8 * i));
}

std::uint32_t get32(std::span<const std::uint8_t> bytes, std::size_t at) {
  if (at > bytes.size() || bytes.size() - at < 4) throw FormatError("rw4: the file ends inside a field");
  return bytes[at] | bytes[at + 1] << 8 | bytes[at + 2] << 16 | std::uint32_t{bytes[at + 3]} << 24;
}

}  // namespace

Rw4Layout rw4_layout(const Rw4File& file) {
  if (file.sections.size() > std::numeric_limits<std::uint32_t>::max() / kTableRowSize ||
      file.sub_references.size() > std::numeric_limits<std::uint32_t>::max() / (8 + kSubReferenceSpare) ||
      file.types.size() > std::numeric_limits<std::uint32_t>::max() / 8) {
    throw std::invalid_argument("rw4: too many sections, sub-references or types");
  }
  const auto indexes = type_indexes(file);
  for (const Rw4Section& section : file.sections) {
    if (!std::has_single_bit(section.alignment)) throw std::invalid_argument("rw4: an alignment is not a power of two");
    if (section.type != kRw4BaseResource && !indexes.contains(section.type)) {
      throw std::invalid_argument("rw4: a section's type is not in the file's list of types");
    }
  }
  Rw4Layout layout;
  layout.section_offsets.resize(file.sections.size());
  Cursor cursor;
  cursor.advance(kManifestOffset + kManifestFieldsSize + types_size(file) + kExternalArenasSize +
                 kSubReferencesHeaderSize + kAtomsSize);
  const auto place = [&](bool buffers) {
    for (std::size_t i = 0; i < file.sections.size(); ++i) {
      const Rw4Section& section = file.sections[i];
      if ((section.type == kRw4BaseResource) != buffers) continue;
      cursor.align(section.alignment);
      layout.section_offsets[i] = cursor.at();
      cursor.advance(section.data.size());
    }
  };
  place(false);
  cursor.align(4);
  layout.table_offset = cursor.at();
  cursor.advance(kTableRowSize * file.sections.size());
  layout.sub_references_offset = cursor.at();
  cursor.advance((8 + kSubReferenceSpare) * file.sub_references.size());
  layout.buffers_offset = cursor.at();
  place(true);
  layout.file_size = cursor.at();
  return layout;
}

std::vector<std::uint8_t> write_rw4(const Rw4File& file) {
  const Rw4Layout layout = rw4_layout(file);
  const auto section_count = static_cast<std::uint32_t>(file.sections.size());
  const auto sub_reference_count = static_cast<std::uint32_t>(file.sub_references.size());
  Bytes out(layout.file_size);
  std::copy(std::begin(kMagic), std::end(kMagic), out.begin());

  // The header's fields. All but the ones named here hold the same values in
  // every file of the game; their meanings are unknown.
  const std::uint32_t by_kind = file.kind == kRw4KindTexture ? 4 : 16;
  std::uint32_t buffers_end = layout.buffers_offset;
  for (std::size_t i = 0; i < file.sections.size(); ++i) {
    if (file.sections[i].type != kRw4BaseResource) continue;
    buffers_end = layout.section_offsets[i] + static_cast<std::uint32_t>(file.sections[i].data.size());
  }
  const std::uint32_t fields[] = {
      file.kind, section_count, section_count, by_kind, 0, layout.table_offset, kManifestOffset, 0, 0, 0,
      layout.buffers_offset, by_kind, buffers_end - layout.buffers_offset, file.kind == kRw4KindSpecial ? 1u : 4u,
      0, 1, 0, 1, file.unknown_64, 4, 0, 1, 0, 1, 0, 1, 0, 0, 0, 0, 0};
  std::size_t at = sizeof kMagic;
  for (const std::uint32_t field : fields) put32(out, std::exchange(at, at + 4), field);

  // The manifest: its own fields, the type list, the "external arenas", the
  // sub-references' header and the "atoms". Each part starts with its type.
  const std::uint32_t types_at = kManifestFieldsSize;
  const std::uint32_t arenas_at = types_at + types_size(file);
  const std::uint32_t references_at = arenas_at + kExternalArenasSize;
  const std::uint32_t atoms_at = references_at + kSubReferencesHeaderSize;
  const auto type_count = static_cast<std::uint32_t>(std::size(kFixedTypes) + file.types.size());
  std::vector<std::uint32_t> manifest = {0x10004, 4, 12, types_at, arenas_at, references_at, atoms_at,
                                         0x10005, type_count, 12};
  manifest.insert(manifest.end(), std::begin(kFixedTypes), std::end(kFixedTypes));
  manifest.insert(manifest.end(), file.types.begin(), file.types.end());
  manifest.insert(manifest.end(), {0x10006, 3, 0x18, file.kind, 0xFFB00000, file.kind, 0, 0, 0});
  manifest.insert(manifest.end(), {0x10007, sub_reference_count, 0, 0, layout.sub_references_offset + 8 * sub_reference_count,
                                   layout.sub_references_offset, sub_reference_count});
  manifest.insert(manifest.end(), {0x10008, 0, 0});
  for (const std::uint32_t field : manifest) put32(out, std::exchange(at, at + 4), field);

  // The sections and their table. A buffer's offset counts from the first buffer.
  const auto indexes = type_indexes(file);
  for (std::size_t i = 0; i < file.sections.size(); ++i) {
    const Rw4Section& section = file.sections[i];
    std::copy(section.data.begin(), section.data.end(), out.begin() + layout.section_offsets[i]);
    const bool buffer = section.type == kRw4BaseResource;
    const std::uint32_t type_index = buffer ? kBaseResourceTypeIndex : indexes.at(section.type);
    const std::uint32_t row[] = {layout.section_offsets[i] - (buffer ? layout.buffers_offset : 0), 0,
                                 static_cast<std::uint32_t>(section.data.size()), section.alignment, type_index, section.type};
    at = layout.table_offset + kTableRowSize * i;
    for (const std::uint32_t field : row) put32(out, std::exchange(at, at + 4), field);
  }
  at = layout.sub_references_offset;
  for (const Rw4SubReference& reference : file.sub_references) {
    put32(out, std::exchange(at, at + 4), reference.section);
    put32(out, std::exchange(at, at + 4), reference.offset);
  }
  return out;
}

Rw4File read_rw4(std::span<const std::uint8_t> bytes) {
  if (bytes.size() < sizeof kMagic || !std::equal(std::begin(kMagic), std::end(kMagic), bytes.begin())) {
    throw FormatError("rw4: the file does not start with the RW4 signature");
  }
  Rw4File file;
  file.kind = get32(bytes, 0x1C);
  file.unknown_64 = get32(bytes, 0x64);
  const std::uint32_t section_count = get32(bytes, 0x24);
  const std::uint32_t table_offset = get32(bytes, 0x30);
  const std::uint32_t buffers_offset = get32(bytes, 0x44);

  // The type list always comes first in the manifest, and the sub-references'
  // header follows the external arenas; the comparison below catches a file
  // that does otherwise.
  const std::uint32_t types_at = kManifestOffset + kManifestFieldsSize;
  const std::uint32_t type_count = get32(bytes, types_at + 4);
  if (type_count < std::size(kFixedTypes) || type_count > (bytes.size() - types_at) / 4) {
    throw FormatError("rw4: the count of section types is wrong");
  }
  for (std::uint32_t i = std::size(kFixedTypes); i < type_count; ++i) file.types.push_back(get32(bytes, types_at + 12 + 4 * i));
  const std::uint32_t references_at = types_at + 12 + 4 * type_count + kExternalArenasSize;
  const std::uint32_t sub_reference_count = get32(bytes, references_at + 4);
  const std::uint32_t sub_references_offset = get32(bytes, references_at + 20);

  if (table_offset > bytes.size() || section_count > (bytes.size() - table_offset) / kTableRowSize) {
    throw FormatError("rw4: the section table runs past the end of the file");
  }
  // Sections never share bytes, so together they are smaller than the file.
  // Checking that first keeps a table whose rows all name the same bytes from
  // using far more memory than the file's size.
  std::uint64_t sections_size = 0;
  for (std::uint32_t i = 0; i < section_count; ++i) sections_size += get32(bytes, table_offset + std::size_t{kTableRowSize} * i + 8);
  if (sections_size > bytes.size()) throw FormatError("rw4: the sections are larger than the file");
  for (std::uint32_t i = 0; i < section_count; ++i) {
    const std::size_t row = table_offset + std::size_t{kTableRowSize} * i;
    Rw4Section section;
    section.type = get32(bytes, row + 20);
    section.alignment = get32(bytes, row + 12);
    const std::uint64_t offset = std::uint64_t{get32(bytes, row)} + (section.type == kRw4BaseResource ? buffers_offset : 0);
    const std::uint32_t size = get32(bytes, row + 8);
    if (offset > bytes.size() || size > bytes.size() - offset) throw FormatError("rw4: a section runs past the end of the file");
    const auto data = bytes.subspan(static_cast<std::size_t>(offset), size);
    section.data.assign(data.begin(), data.end());
    file.sections.push_back(std::move(section));
  }
  if (sub_references_offset > bytes.size() || sub_reference_count > (bytes.size() - sub_references_offset) / 8) {
    throw FormatError("rw4: the sub-references run past the end of the file");
  }
  for (std::uint32_t i = 0; i < sub_reference_count; ++i) {
    file.sub_references.push_back({get32(bytes, sub_references_offset + 8 * i), get32(bytes, sub_references_offset + 8 * i + 4)});
  }

  // Everything else in the file follows from what was read. Writing the file
  // back and comparing checks all of it at once: the header's fixed values,
  // where each section sits, and that the bytes between sections are zero.
  // The size is compared before writing, so that a wrong alignment cannot
  // make the writer build a file far larger than the one read.
  Bytes rewritten;
  try {
    if (rw4_layout(file).file_size != bytes.size()) throw FormatError("rw4: the file's size differs from what the writer produces");
    rewritten = write_rw4(file);
  } catch (const std::invalid_argument& error) {
    throw FormatError(error.what());
  }
  if (!std::ranges::equal(rewritten, bytes)) {
    throw FormatError("rw4: the header or the layout differs from what the writer produces");
  }
  return file;
}

}  // namespace spode::formats
