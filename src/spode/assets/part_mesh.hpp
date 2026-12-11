#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "spode/formats/rw4.hpp"

namespace spode::assets {

// The triangles of an RW4 model file, in a form that is ready to draw.

struct PartVertex {
  std::array<float, 3> position{};
  // A unit vector, or zeros if the file gives the vertex no normal.
  std::array<float, 3> normal{};
  // The first set of texture coordinates, or zeros if the file has none. The
  // game's files hold values outside 0 to 1, which wrap around the texture.
  std::array<float, 2> uv{};
  bool operator==(const PartVertex&) const = default;
};

struct PartMesh {
  std::vector<PartVertex> vertices;
  // Three to a triangle, each an index into `vertices`.
  std::vector<std::uint32_t> indices;
  bool has_normals = false;
  bool has_uvs = false;
  bool operator==(const PartMesh&) const = default;
};

// Gathers every mesh of a model file into one list of triangles, in the
// file's order. A vertex buffer that several meshes draw from is copied once. What each mesh is drawn with (its compiled state) is not
// read, and neither are bones: the vertices are where the file puts them.
//
// Read from each vertex: the position (three floats), the normal if there is
// one (three floats, or four bytes of which the first three hold the vector's
// components as 0 to 255 for -1 to 1), and the first texture coordinates if
// they are two floats. With that reading of the bytes, the normals of the
// game's models have unit length and point the way their triangles face.
//
// Throws FormatError if the file has no mesh, or holds a mesh this does not
// cover: one that is not a list of triangles with 16 or 32-bit indices, that
// has no vertex buffer or more than one (a mesh whose vertices come from blend
// shapes has none), whose positions are not three floats, or whose indices or
// buffers do not fit each other.
PartMesh read_part_mesh(const formats::Rw4File& file);

}  // namespace spode::assets
