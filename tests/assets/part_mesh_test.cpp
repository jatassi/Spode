#include "spode/assets/part_mesh.hpp"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include "../formats/check.hpp"
#include "spode/formats/format_error.hpp"
#include "spode/formats/rw4_objects.hpp"

using namespace spode::formats;
using spode::assets::PartMesh;
using spode::assets::read_part_mesh;
using Bytes = std::vector<std::uint8_t>;

namespace {

void put_float(Bytes& out, float value) {
  std::uint8_t bytes[4];
  std::memcpy(bytes, &value, 4);
  out.insert(out.end(), bytes, bytes + 4);
}

// What make_model() builds: a square of four vertices and two triangles. Each
// vertex is a position, a normal in four bytes, and texture coordinates.
struct Model {
  Rw4VertexDescription description;
  Rw4VertexBuffer vertices;
  Rw4IndexBuffer indices;
  Rw4Mesh mesh;
  Bytes vertex_data;
  Bytes index_data{0, 0, 1, 0, 2, 0, 2, 0, 1, 0, 3, 0};

  Model() {
    description.vertex_size = 24;
    description.elements = {{0, 0, 2, 0, 0, 0, 0}, {0, 12, 5, 0, 3, 0, 2}, {0, 16, 1, 0, 5, 0, 6}};
    const float corners[4][2] = {{0, 0}, {1, 0}, {0, 1}, {1, 1}};
    for (const auto& corner : corners) {
      put_float(vertex_data, corner[0]);
      put_float(vertex_data, corner[1]);
      put_float(vertex_data, 2.5f);
      vertex_data.insert(vertex_data.end(), {255, 0, 127, 9});
      put_float(vertex_data, corner[0] * 0.5f);
      put_float(vertex_data, corner[1] - 1.0f);
    }
    vertices.description = 2;
    vertices.vertex_count = 4;
    vertices.vertex_size = 24;
    vertices.data = 0;
    indices.index_count = 6;
    indices.data = 1;
    mesh.index_buffer = 4;
    mesh.triangle_count = 2;
    mesh.index_count = 6;
    mesh.vertex_count = 4;
    mesh.vertex_buffers = {3};
  }

  // Sections 0 to 5: vertex data, index data, description, vertex buffer,
  // index buffer, mesh.
  Rw4File file() const {
    Rw4File out;
    out.sections = {{kRw4BaseResource, 4, vertex_data},
                    {kRw4BaseResource, 4, index_data},
                    {kRw4VertexDescription, 4, write_rw4_vertex_description(description)},
                    {kRw4VertexBuffer, 4, write_rw4_vertex_buffer(vertices)},
                    {kRw4IndexBuffer, 4, write_rw4_index_buffer(indices)},
                    {kRw4Mesh, 4, write_rw4_mesh(mesh)}};
    return out;
  }
};

bool near(float a, float b) { return std::fabs(a - b) < 1e-6f; }

void test_square() {
  const PartMesh mesh = read_part_mesh(Model().file());
  CHECK(mesh.has_normals && mesh.has_uvs);
  CHECK(mesh.vertices.size() == 4);
  CHECK((mesh.indices == std::vector<std::uint32_t>{0, 1, 2, 2, 1, 3}));
  CHECK((mesh.vertices[3].position == std::array<float, 3>{1, 1, 2.5f}));
  CHECK((mesh.vertices[3].uv == std::array<float, 2>{0.5f, 0}));
  CHECK((mesh.vertices[2].uv == std::array<float, 2>{0, 0}));
  CHECK((mesh.vertices[1].uv == std::array<float, 2>{0.5f, -1}));
  // Bytes 255, 0 and 127 are 1, -1 and just under 0; the fourth byte is not used.
  CHECK(near(mesh.vertices[0].normal[0], 1) && near(mesh.vertices[0].normal[1], -1));
  CHECK(near(mesh.vertices[0].normal[2], -0.5f / 127.5f));
}

void test_other_layouts() {
  // A normal of three floats, 32-bit indices, and a mesh that draws only the
  // second triangle.
  Model model;
  model.description.vertex_size = model.vertices.vertex_size = 32;
  model.description.elements = {{0, 4, 2, 0, 0, 0, 0}, {0, 16, 2, 0, 3, 0, 2}};
  model.vertex_data.clear();
  for (int i = 0; i < 4; ++i) {
    for (const float value : {9.0f, float(i), 0.0f, 0.0f, 0.0f, 0.25f, -1.0f, 9.0f}) put_float(model.vertex_data, value);
  }
  model.indices.format = 102;
  model.index_data = {0, 0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0, 2, 0, 0, 0, 1, 0, 0, 0, 3, 0, 0, 0};
  model.mesh.first_index = 3;
  model.mesh.index_count = 3;
  const PartMesh mesh = read_part_mesh(model.file());
  CHECK(mesh.has_normals && !mesh.has_uvs);
  CHECK((mesh.indices == std::vector<std::uint32_t>{2, 1, 3}));
  CHECK((mesh.vertices[3].position == std::array<float, 3>{3, 0, 0}));
  CHECK((mesh.vertices[3].normal == std::array<float, 3>{0, 0.25f, -1}));
  CHECK((mesh.vertices[3].uv == std::array<float, 2>{0, 0}));

  // Positions alone.
  Model bare;
  bare.description.elements.resize(1);
  const PartMesh plain = read_part_mesh(bare.file());
  CHECK(!plain.has_normals && !plain.has_uvs);
  CHECK((plain.vertices[1].position == std::array<float, 3>{1, 0, 2.5f}));
  CHECK((plain.vertices[1].normal == std::array<float, 3>{0, 0, 0}));

  // Elements of a kind that is not read are passed over: texture coordinates
  // that are not two floats, and a second set of them.
  Model odd;
  odd.description.elements[2].type = 5;
  odd.description.elements.push_back({0, 16, 1, 0, 5, 1, 7});
  CHECK(!read_part_mesh(odd.file()).has_uvs);
}

void test_two_meshes() {
  // A second mesh, with vertices of its own that have no normal: its indices
  // follow the first mesh's vertices, and the file as a whole has no normals.
  const Model model;
  Rw4File file = model.file();
  Rw4VertexDescription description = model.description;
  description.elements.erase(description.elements.begin() + 1);
  Rw4VertexBuffer vertices = model.vertices;
  vertices.description = 6;
  vertices.vertex_count = 3;
  Rw4Mesh mesh = model.mesh;
  mesh.vertex_buffers = {7};
  mesh.index_count = 3;
  file.sections.push_back({kRw4VertexDescription, 4, write_rw4_vertex_description(description)});
  file.sections.push_back({kRw4VertexBuffer, 4, write_rw4_vertex_buffer(vertices)});
  file.sections.push_back({kRw4Mesh, 4, write_rw4_mesh(mesh)});
  const PartMesh both = read_part_mesh(file);
  CHECK(both.vertices.size() == 7);
  CHECK((both.indices == std::vector<std::uint32_t>{0, 1, 2, 2, 1, 3, 4, 5, 6}));
  CHECK(!both.has_normals && both.has_uvs);
  CHECK((both.vertices[6].position == std::array<float, 3>{0, 1, 2.5f}));

  // A third mesh that draws from the first one's vertex buffer, which is not
  // copied again.
  mesh.vertex_buffers = {3};
  mesh.first_index = 3;
  file.sections.push_back({kRw4Mesh, 4, write_rw4_mesh(mesh)});
  const PartMesh shared = read_part_mesh(file);
  CHECK(shared.vertices == both.vertices);
  CHECK((shared.indices == std::vector<std::uint32_t>{0, 1, 2, 2, 1, 3, 4, 5, 6, 2, 1, 3}));
}

template <typename Change>
void check_refused(Change change) {
  Model model;
  change(model);
  CHECK_THROWS(read_part_mesh(model.file()), FormatError);
}

void test_refusals() {
  Rw4File empty;
  CHECK_THROWS(read_part_mesh(empty), FormatError);
  check_refused([](Model& m) { m.mesh.primitive_type = 5; });  // a triangle strip
  check_refused([](Model& m) { m.mesh.vertex_buffers = {kRw4NoReference}; });
  check_refused([](Model& m) { m.mesh.vertex_buffers = {3, 3}; });
  check_refused([](Model& m) { m.mesh.vertex_buffers = {4}; });  // not a vertex buffer
  check_refused([](Model& m) { m.vertices.data = 2; });          // not a buffer
  check_refused([](Model& m) { m.description.elements[0].type = 3; });  // four floats
  check_refused([](Model& m) { m.description.elements.erase(m.description.elements.begin()); });
  check_refused([](Model& m) { m.description.elements[2].offset = 17; });
  check_refused([](Model& m) { m.vertices.vertex_size = 0; });
  check_refused([](Model& m) { m.vertex_data.pop_back(); });
  check_refused([](Model& m) { m.indices.format = 100; });
  check_refused([](Model& m) { m.index_data.pop_back(); });
  check_refused([](Model& m) { m.mesh.first_index = 1; });
  check_refused([](Model& m) { m.mesh.index_count = 5; });
  check_refused([](Model& m) { m.index_data[10] = 4; });  // an index past the last vertex
}

}  // namespace

int main() {
  test_square();
  test_other_layouts();
  test_two_meshes();
  test_refusals();
  return check_result();
}
