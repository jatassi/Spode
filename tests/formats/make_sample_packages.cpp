// Writes the packages the spode-dbpf-roundtrip tests run on.
// Usage: make_sample_packages <directory>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "spode/formats/adventure_model.hpp"
#include "spode/formats/creation_data.hpp"
#include "spode/formats/creation_png.hpp"
#include "spode/formats/dbpf.hpp"
#include "spode/formats/material_links.hpp"
#include "spode/formats/png.hpp"
#include "spode/formats/prop.hpp"
#include "spode/formats/refpack.hpp"
#include "spode/formats/shader_fragments.hpp"
#include "spode/formats/shader_package.hpp"
#include "spode/formats/spore_model.hpp"

using namespace spode::formats;
using Bytes = std::vector<std::uint8_t>;

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  const std::filesystem::path root = argv[1];

  const Bytes hello = {'h', 'e', 'l', 'l', 'o'};
  const Bytes packed = refpack_compress(Bytes(300, std::uint8_t{'z'}));
  const auto build = [&](const Bytes& second) {
    DbpfPackage package;
    package.raw_header.assign(kDbpfHeaderSize, 0x5A);  // unknown header bytes must survive
    DbpfEntry a, b;
    a.key = {1, 2, 3};
    a.stored_size = a.memory_size = static_cast<std::uint32_t>(hello.size());
    b.key = {4, 5, 6};
    b.stored_size = static_cast<std::uint32_t>(second.size());
    b.memory_size = 300;
    b.compression = kDbpfStoredRefPack;
    package.entries = {a, b};
    std::ostringstream out;
    write_dbpf(out, package, [&](std::size_t i) { return i == 0 ? hello : second; });
    return out.str();
  };
  const auto read_back = [](const std::string& bytes) {
    std::istringstream in(bytes);
    return read_dbpf(in);
  };
  const auto save = [&](const std::filesystem::path& relative, const std::string& bytes) {
    std::filesystem::create_directories((root / relative).parent_path());
    std::ofstream(root / relative, std::ios::binary) << bytes;
  };

  const std::string good = build(packed);
  save("good/a.package", good);
  save("good/nested/B.PACKAGE", good);
  save("good/ignored.txt", "not a package");
  // Bytes after the index: reading works, but writing back cannot reproduce them.
  save("trailing/a.package", good + "x");
  // Laid out as the game's packages are: resources out of index order, with
  // bytes that no entry refers to before them and before the index.
  DbpfPackage reordered = read_back(good);
  reordered.entries[1].offset = 100;
  reordered.entries[0].offset = 100 + packed.size();
  reordered.index_offset = 105 + packed.size() + 3;
  std::ostringstream out;
  write_dbpf_in_place(
      out, reordered, [&](std::size_t i) { return i == 0 ? hello : packed; },
      [](std::uint64_t, std::uint64_t size) { return Bytes(static_cast<std::size_t>(size), std::uint8_t{'u'}); });
  save("good/reordered.package", out.str());
  // A compressed resource that does not decode, in a package that otherwise round-trips.
  Bytes corrupt = packed;
  corrupt[4] = 200;  // declares the wrong size
  save("corrupt/a.package", build(corrupt));
  save("garbage/a.package", "this is not a package");

  // Packages for spode-prop-roundtrip: two PROP files, one of them compressed,
  // beside a resource of another type; and one PROP file that does not parse.
  Property number, key;
  number.id = 1;
  number.type = PropType::Int32;
  number.flags = 0x001C;
  number.values = std::vector<std::int32_t>(100, 7);
  key.id = 2;
  key.type = PropType::Key;
  key.values = std::vector<PropKey>{{1, 2, 3}};
  key.padding = {0xDE, 0xAD, 0xBE, 0xEF};
  const Bytes props = write_prop(PropertyList{{number, key}});
  const auto build_props = [&](const Bytes& first) {
    const std::vector<Bytes> stored = {first, refpack_compress(props), hello};
    DbpfPackage package;
    for (std::size_t i = 0; i < stored.size(); ++i) {
      DbpfEntry entry;
      entry.key = {i < 2 ? kPropResourceType : 9, 0, static_cast<std::uint32_t>(0xA0 + i)};
      entry.stored_size = entry.memory_size = static_cast<std::uint32_t>(stored[i].size());
      package.entries.push_back(entry);
    }
    package.entries[1].memory_size = static_cast<std::uint32_t>(props.size());
    package.entries[1].compression = kDbpfStoredRefPack;
    std::ostringstream packed_out;
    write_dbpf(packed_out, package, [&](std::size_t i) { return stored[i]; });
    return packed_out.str();
  };
  save("props-good/a.package", build_props(props));
  Bytes cut = props;
  cut.pop_back();
  save("props-bad/a.package", build_props(cut));

  // Packages for spode-creation-roundtrip. The good one holds a creation with an XML model and its data
  // hidden in the pixels, an adventure with its data in a chunk, a PNG with no creation, a PNG of another
  // size, and a resource that is not a PNG. The bad one's first creation has a header the reader does not
  // accept, and the bad-model one's first creation has a model that is not the XML the game writes.
  SporeModel xml_model;
  xml_model.blocks.resize(1);
  xml_model.blocks[0].paints.resize(2);
  xml_model.blocks[0].handles.resize(3);
  AdventureModel adventure;
  Property flag;
  flag.id = 7;
  flag.values = std::vector<bool>{true};
  adventure.properties.properties = {flag};
  adventure.package = Bytes(good.begin(), good.end());  // the two-resource package from above
  Creation creation;
  creation.rgba.assign(kCreationSide * kCreationSide * 4, 0x80);
  CreationData data;
  data.header.version = 5;
  data.header.key.type = 0x1234;
  data.header.name = "Sample";
  data.model = {'<', 'm', '/', '>'};
  creation.data = write_creation_data(data);
  const Bytes bad_model = write_png(write_creation(creation));
  data.model = write_spore_model(xml_model);
  creation.data = write_creation_data(data);
  const Bytes in_pixels = write_png(write_creation(creation));
  creation.data[5 + 3] = '4';  // version 4
  const Bytes bad_header = write_png(write_creation(creation));
  creation.storage = CreationStorage::Chunk;
  data.header.version = 6;
  data.header.parent_id = 7;
  data.header.key.type = kAdventureType;
  data.model = write_adventure_model(adventure);
  creation.data = write_creation_data(data);
  const Bytes in_chunk = write_png(write_creation(creation));
  PngImage plain;
  plain.width = plain.height = kCreationSide;
  plain.rgba.assign(creation.rgba.size(), 0x80);
  PngImage small;
  small.width = small.height = 2;
  small.rgba.assign(16, 0x80);
  const auto build_pngs = [&](const Bytes& first) {
    const std::vector<Bytes> stored = {first, in_chunk, write_png(plain), write_png(small), hello, hello};
    DbpfPackage package;
    for (std::size_t i = 0; i < stored.size(); ++i) {
      DbpfEntry entry;
      // The fifth resource is not of the PNG type. The sixth is, but is not a PNG.
      entry.key = {i == 4 ? 9u : 0x2F7D0004u, 0, static_cast<std::uint32_t>(0xC0 + i)};
      entry.stored_size = entry.memory_size = static_cast<std::uint32_t>(stored[i].size());
      package.entries.push_back(entry);
    }
    std::ostringstream packed_out;
    write_dbpf(packed_out, package, [&](std::size_t i) { return stored[i]; });
    return packed_out.str();
  };
  save("creations-good/a.package", build_pngs(in_pixels));
  save("creations-good/loose.PNG", std::string(in_pixels.begin(), in_pixels.end()));
  save("creations-bad/a.package", build_pngs(bad_header));
  save("creations-bad-model/a.package", build_pngs(bad_model));
  // A creation PNG damaged in its image data: it cannot be read, which the tool must report as a failure.
  Bytes damaged = in_pixels;
  damaged[damaged.size() - 20] ^= 1;
  save("creations-damaged/a.png", std::string(damaged.begin(), damaged.end()));
  // The same thumbnail with a chunk that the game does not write, as a paint program would save it.
  Bytes foreign(in_pixels.begin(), in_pixels.begin() + 33);
  Bytes text_chunk = {0, 0, 0, 0, 't', 'E', 'X', 't'};
  const std::uint32_t text_checksum = png_checksum({'t', 'E', 'X', 't'}, {});
  for (int shift = 24; shift >= 0; shift -= 8) text_chunk.push_back(static_cast<std::uint8_t>(text_checksum >> shift));
  foreign.insert(foreign.end(), text_chunk.begin(), text_chunk.end());
  foreign.insert(foreign.end(), in_pixels.begin() + 33, in_pixels.end());
  save("creations-good/foreign.png", std::string(foreign.begin(), foreign.end()));
  // A creation that decodes but does not come back identical: its chunk holds a valid zlib stream that
  // stores the data uncompressed, which is not how the writer compresses it.
  const Bytes& stored_data = creation.data;
  std::uint32_t adler_a = 1, adler_b = 0;
  for (const std::uint8_t byte : stored_data) {
    adler_a = (adler_a + byte) % 65521;
    adler_b = (adler_b + adler_a) % 65521;
  }
  const auto size = static_cast<std::uint16_t>(stored_data.size());
  Bytes stream = {0x78, 0x01, 0x01, static_cast<std::uint8_t>(size), static_cast<std::uint8_t>(size >> 8),
                  static_cast<std::uint8_t>(~size), static_cast<std::uint8_t>(~size >> 8)};
  stream.insert(stream.end(), stored_data.begin(), stored_data.end());
  for (const std::uint32_t half : {adler_b, adler_a}) {
    stream.push_back(static_cast<std::uint8_t>(half >> 8));
    stream.push_back(static_cast<std::uint8_t>(half));
  }
  PngImage differs = write_creation(creation);
  Bytes& chunk = differs.trailing.front().data;
  const Bytes magic(chunk.begin(), chunk.begin() + 4);
  chunk.assign(magic.begin(), magic.end());
  chunk.insert(chunk.end(), 4, 0);
  chunk.insert(chunk.end(), stream.begin(), stream.end());
  for (int shift = 0; shift < 32; shift += 8) chunk.push_back(static_cast<std::uint8_t>(stream.size() >> shift));
  chunk.insert(chunk.end(), magic.begin(), magic.end());
  const Bytes differs_file = write_png(differs);
  save("creations-differ/a.png", std::string(differs_file.begin(), differs_file.end()));

  // Packages for spode-smt-roundtrip. The good one holds a shader package (stored compressed), a
  // shader fragments file, a material links file and a resource of another type. The made-up
  // bytecode is also saved by itself, to compare with what the tool extracts.
  const Bytes vertex_code = {0x00, 0x03, 0xFE, 0xFF, 'v', 's', '!', '!'};
  const Bytes pixel_code = {0x00, 0x03, 0xFF, 0xFF, 'p', 's'};
  ShaderPackage shaders;
  StandardShader& standard = shaders.standard_shaders.emplace_back();
  standard.header.id = 0xABCDEF01;
  StandardShaderEntry& pair = standard.entries.emplace_back();
  pair.index = 2;
  pair.vertex_bytecode = vertex_code;
  pair.pixel_bytecode = pixel_code;
  standard.entries.emplace_back().index = 5;  // no bytecode: nothing to extract
  shaders.builders.emplace_back().entries.emplace_back().vertex_selectors.emplace_back().fragment_index = 1;
  shaders.vertex_shaders.emplace_back().bytecode = vertex_code;
  shaders.pixel_shaders.emplace_back();  // no bytecode
  shaders.pixel_shaders.emplace_back().bytecode = Bytes(40, 0x77);
  shaders.name = "Sample";
  const Bytes shader_file = write_shader_package(shaders);
  ShaderFragments fragments;
  fragments.vertex_fragments.resize(kVertexFragmentCount);
  fragments.pixel_fragments.resize(kPixelFragmentCount);
  fragments.vertex_fragments[0].flags = fragments.vertex_fragments[9].flags = kFragmentDefined;
  fragments.pixel_fragments[3].flags = kFragmentDefined | kFragmentHasName;
  fragments.pixel_fragments[3].name = "sample";
  const Bytes fragments_file = write_shader_fragments(fragments);
  const Bytes links_file = write_material_links(MaterialLinks{{{7, 1, {{1, 2}, {3, 4}}}, {8, 1, {}}}});
  const auto build_smt = [&](const Bytes& shader_bytes, std::uint32_t links_group) {
    const std::vector<Bytes> stored = {refpack_compress(shader_bytes), fragments_file, links_file, hello};
    const std::uint32_t groups[] = {kSmtShaderPackageGroup, kSmtShaderFragmentsGroup, links_group, 0};
    DbpfPackage package;
    for (std::size_t i = 0; i < stored.size(); ++i) {
      DbpfEntry entry;
      entry.key = {i < 3 ? kSmtResourceType : 9, groups[i], 3};
      entry.stored_size = entry.memory_size = static_cast<std::uint32_t>(stored[i].size());
      package.entries.push_back(entry);
    }
    package.entries[0].memory_size = static_cast<std::uint32_t>(shader_bytes.size());
    package.entries[0].compression = kDbpfStoredRefPack;
    std::ostringstream packed_out;
    write_dbpf(packed_out, package, [&](std::size_t i) { return stored[i]; });
    return packed_out.str();
  };
  save("smt-good/sub/a.package", build_smt(shader_file, kSmtMaterialLinksGroup));
  save("smt-expected/vertex.vso", std::string(vertex_code.begin(), vertex_code.end()));
  save("smt-expected/pixel.pso", std::string(pixel_code.begin(), pixel_code.end()));
  save("smt-expected/pixel-1.pso", std::string(40, 0x77));
  // Three ways to fail: a shader package cut short, one with a byte added, and an .smt file in an unknown group.
  Bytes cut_shaders = shader_file;
  cut_shaders.pop_back();
  save("smt-cut/a.package", build_smt(cut_shaders, kSmtMaterialLinksGroup));
  Bytes long_shaders = shader_file;
  long_shaders.push_back(0);
  save("smt-long/a.package", build_smt(long_shaders, kSmtMaterialLinksGroup));
  save("smt-group/a.package", build_smt(shader_file, 0x40212009));
  // For the extraction's failures: a package whose folder of extracted files gets the same name as the
  // good package's, and a file where the tool would make its output folder.
  save("smt-good-twin/sub_a.package", build_smt(shader_file, kSmtMaterialLinksGroup));
  save("smt-not-a-folder", "a file");
  return 0;
}
