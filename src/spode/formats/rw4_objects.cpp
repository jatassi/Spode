#include "spode/formats/rw4_objects.hpp"

#include <limits>
#include <stdexcept>

#include "spode/formats/format_error.hpp"

namespace spode::formats {
namespace {

using Bytes = std::vector<std::uint8_t>;

// Reads little-endian fields one after the other.
class Reader {
 public:
  explicit Reader(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}
  std::size_t left() const { return bytes_.size() - at_; }
  std::uint32_t u32() { return take(4); }
  std::uint16_t u16() { return static_cast<std::uint16_t>(take(2)); }
  std::uint8_t u8() { return static_cast<std::uint8_t>(take(1)); }
  // A count of items of `item_size` bytes each, which must be all that is
  // left of the section once `after` more bytes of fields are read.
  std::uint32_t count(std::uint32_t value, std::size_t item_size, std::size_t after = 0) const {
    if (left() < after || (left() - after) % item_size != 0 || (left() - after) / item_size != value) {
      throw FormatError("rw4: a section's size does not fit its count");
    }
    return value;
  }
  void end() const {
    if (left() != 0) throw FormatError("rw4: a section is larger than its type");
  }

 private:
  std::uint32_t take(std::size_t width) {
    if (left() < width) throw FormatError("rw4: a section is smaller than its type");
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < width; ++i) value |= std::uint32_t{bytes_[at_ + i]} << (8 * i);
    at_ += width;
    return value;
  }
  std::span<const std::uint8_t> bytes_;
  std::size_t at_ = 0;
};

class Writer {
 public:
  Writer& u32(std::uint32_t value) { return put(value, 4); }
  Writer& u16(std::uint16_t value) { return put(value, 2); }
  Writer& u8(std::uint8_t value) { return put(value, 1); }
  // A count that must fit the 32-bit (or narrower) field that holds it.
  Writer& count(std::size_t value, std::size_t width = 4) {
    if (value > (width == 2 ? 0xFFFFu : std::numeric_limits<std::uint32_t>::max())) {
      throw std::invalid_argument("rw4: too many items for a section");
    }
    return put(static_cast<std::uint32_t>(value), width);
  }
  Bytes bytes;

 private:
  Writer& put(std::uint32_t value, std::size_t width) {
    for (std::size_t i = 0; i < width; ++i) bytes.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
    return *this;
  }
};

}  // namespace

std::optional<std::size_t> rw4_referenced_section(const Rw4File& file, std::uint32_t reference) {
  if (reference == kRw4NoReference) return std::nullopt;
  const std::uint32_t kind = reference >> 22, index = reference & 0x3FFFFF;
  if (kind == 0 && index < file.sections.size()) return index;
  if (kind == 2 && index < file.sub_references.size() && file.sub_references[index].section < file.sections.size()) {
    return file.sub_references[index].section;
  }
  throw FormatError("rw4: a reference names nothing in the file");
}

Rw4Raster read_rw4_raster(std::span<const std::uint8_t> section) {
  Reader in(section);
  Rw4Raster r;
  r.format = in.u32();
  r.flags = in.u16();
  r.volume_depth = in.u16();
  r.runtime_texture = in.u32();
  r.width = in.u16();
  r.height = in.u16();
  r.unknown_10 = in.u8();
  r.mipmap_levels = in.u8();
  r.unknown_12 = in.u16();
  r.unknown_14 = in.u32();
  r.unknown_18 = in.u32();
  r.data = in.u32();
  in.end();
  return r;
}

Bytes write_rw4_raster(const Rw4Raster& r) {
  Writer out;
  out.u32(r.format).u16(r.flags).u16(r.volume_depth).u32(r.runtime_texture).u16(r.width).u16(r.height);
  out.u8(r.unknown_10).u8(r.mipmap_levels).u16(r.unknown_12).u32(r.unknown_14).u32(r.unknown_18).u32(r.data);
  return out.bytes;
}

Rw4VertexDescription read_rw4_vertex_description(std::span<const std::uint8_t> section) {
  Reader in(section);
  Rw4VertexDescription d;
  d.unknown_00 = in.u32();
  d.unknown_04 = in.u32();
  d.runtime_declaration = in.u32();
  const std::uint16_t count = in.u16();
  d.unknown_0e = in.u8();
  d.vertex_size = in.u8();
  d.element_flags = in.u32();
  d.unknown_14 = in.u32();
  d.elements.resize(in.count(count, 12));
  for (Rw4VertexElement& e : d.elements) {
    e.stream = in.u16();
    e.offset = in.u16();
    e.type = in.u8();
    e.method = in.u8();
    e.usage = in.u8();
    e.usage_index = in.u8();
    e.rw_usage = in.u32();
  }
  return d;
}

Bytes write_rw4_vertex_description(const Rw4VertexDescription& d) {
  Writer out;
  out.u32(d.unknown_00).u32(d.unknown_04).u32(d.runtime_declaration).count(d.elements.size(), 2);
  out.u8(d.unknown_0e).u8(d.vertex_size).u32(d.element_flags).u32(d.unknown_14);
  for (const Rw4VertexElement& e : d.elements) {
    out.u16(e.stream).u16(e.offset).u8(e.type).u8(e.method).u8(e.usage).u8(e.usage_index).u32(e.rw_usage);
  }
  return out.bytes;
}

Rw4VertexBuffer read_rw4_vertex_buffer(std::span<const std::uint8_t> section) {
  Reader in(section);
  Rw4VertexBuffer b;
  b.description = in.u32();
  b.runtime_buffer = in.u32();
  b.base_vertex = in.u32();
  b.vertex_count = in.u32();
  b.unknown_10 = in.u32();
  b.vertex_size = in.u32();
  b.data = in.u32();
  in.end();
  return b;
}

Bytes write_rw4_vertex_buffer(const Rw4VertexBuffer& b) {
  Writer out;
  out.u32(b.description).u32(b.runtime_buffer).u32(b.base_vertex).u32(b.vertex_count);
  out.u32(b.unknown_10).u32(b.vertex_size).u32(b.data);
  return out.bytes;
}

Rw4IndexBuffer read_rw4_index_buffer(std::span<const std::uint8_t> section) {
  Reader in(section);
  Rw4IndexBuffer b;
  b.runtime_buffer = in.u32();
  b.start_index = in.u32();
  b.index_count = in.u32();
  b.usage = in.u32();
  b.format = in.u32();
  b.primitive_type = in.u32();
  b.data = in.u32();
  in.end();
  return b;
}

Bytes write_rw4_index_buffer(const Rw4IndexBuffer& b) {
  Writer out;
  out.u32(b.runtime_buffer).u32(b.start_index).u32(b.index_count).u32(b.usage);
  out.u32(b.format).u32(b.primitive_type).u32(b.data);
  return out.bytes;
}

Rw4Mesh read_rw4_mesh(std::span<const std::uint8_t> section) {
  Reader in(section);
  Rw4Mesh m;
  m.unknown_00 = in.u32();
  m.primitive_type = in.u32();
  m.index_buffer = in.u32();
  m.triangle_count = in.u32();
  const std::uint32_t count = in.u32();
  m.first_index = in.u32();
  m.index_count = in.u32();
  m.first_vertex = in.u32();
  m.vertex_count = in.u32();
  m.vertex_buffers.resize(in.count(count, 4));
  for (std::uint32_t& buffer : m.vertex_buffers) buffer = in.u32();
  return m;
}

Bytes write_rw4_mesh(const Rw4Mesh& m) {
  Writer out;
  out.u32(m.unknown_00).u32(m.primitive_type).u32(m.index_buffer).u32(m.triangle_count).count(m.vertex_buffers.size());
  out.u32(m.first_index).u32(m.index_count).u32(m.first_vertex).u32(m.vertex_count);
  for (const std::uint32_t buffer : m.vertex_buffers) out.u32(buffer);
  return out.bytes;
}

Rw4MeshStateLink read_rw4_mesh_state_link(std::span<const std::uint8_t> section) {
  Reader in(section);
  Rw4MeshStateLink link;
  link.mesh = in.u32();
  link.states.resize(in.count(in.u32(), 4));
  for (std::uint32_t& state : link.states) state = in.u32();
  return link;
}

Bytes write_rw4_mesh_state_link(const Rw4MeshStateLink& link) {
  Writer out;
  out.u32(link.mesh).count(link.states.size());
  for (const std::uint32_t state : link.states) out.u32(state);
  return out.bytes;
}

// A skeleton is six fields, then the bones' names, flags and parents, each
// an array of 32-bit values. The first three fields are the file offsets of
// the flags, the parents and the names.
Rw4Skeleton read_rw4_skeleton(std::span<const std::uint8_t> section, std::uint32_t section_offset) {
  Reader in(section);
  const std::uint32_t flags_at = in.u32(), parents_at = in.u32(), names_at = in.u32();
  const std::uint32_t count = in.count(in.u32(), 12, 8);
  Rw4Skeleton s;
  s.id = in.u32();
  const std::uint32_t count_again = in.u32();
  const std::uint64_t arrays = std::uint64_t{section_offset} + 24;
  if (count_again != count || names_at != arrays || flags_at != arrays + 4 * std::uint64_t{count} ||
      parents_at != arrays + 8 * std::uint64_t{count}) {
    throw FormatError("rw4: a skeleton's arrays are not where the writer puts them");
  }
  s.bones.resize(count);
  for (Rw4Bone& bone : s.bones) bone.name = in.u32();
  for (Rw4Bone& bone : s.bones) bone.flags = in.u32();
  for (Rw4Bone& bone : s.bones) bone.parent = static_cast<std::int32_t>(in.u32());
  return s;
}

Bytes write_rw4_skeleton(const Rw4Skeleton& s, std::uint32_t section_offset) {
  const std::uint64_t end = std::uint64_t{section_offset} + 24 + 12 * std::uint64_t{s.bones.size()};
  if (end > std::numeric_limits<std::uint32_t>::max()) throw std::invalid_argument("rw4: a skeleton would pass 4 GB");
  const auto count = static_cast<std::uint32_t>(s.bones.size());
  const std::uint32_t arrays = section_offset + 24;
  Writer out;
  out.u32(arrays + 4 * count).u32(arrays + 8 * count).u32(arrays).u32(count).u32(s.id).u32(count);
  for (const Rw4Bone& bone : s.bones) out.u32(bone.name);
  for (const Rw4Bone& bone : s.bones) out.u32(bone.flags);
  for (const Rw4Bone& bone : s.bones) out.u32(static_cast<std::uint32_t>(bone.parent));
  return out.bytes;
}

Rw4Animations read_rw4_animations(std::span<const std::uint8_t> section) {
  Reader in(section);
  Rw4Animations a;
  a.self_reference = in.u32();
  a.entries.resize(in.count(in.u32(), 8));
  for (Rw4Animations::Entry& entry : a.entries) {
    entry.id = in.u32();
    entry.animation = in.u32();
  }
  return a;
}

Bytes write_rw4_animations(const Rw4Animations& a) {
  Writer out;
  out.u32(a.self_reference).count(a.entries.size());
  for (const Rw4Animations::Entry& entry : a.entries) out.u32(entry.id).u32(entry.animation);
  return out.bytes;
}

}  // namespace spode::formats
