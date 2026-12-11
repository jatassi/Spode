#include "spode/formats/spore_model.hpp"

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

// A model written for this test, with two blocks. The first has every optional element and the second has
// none. Some of its 32-bit IDs are ones the game's models use; the placement is invented. Lines end with
// "\n" here and with "\r\n" in the model.
constexpr std::string_view kSample = R"(<?xml version="1.0" encoding="UTF-8"?><sporemodel>
  <formatversion>16</formatversion>
  <properties>
    <modeltype>0x9ea3031a</modeltype>
    <skineffect1>0x00000001</skineffect1>
    <skineffect2>0x00000002</skineffect2>
    <skineffect3>0xfffffffe</skineffect3>
    <skineffectseed1>1234</skineffectseed1>
    <skineffectseed2>0</skineffectseed2>
    <skineffectseed3>4294967295</skineffectseed3>
    <skincolor1>0.5,0.250000,1</skincolor1>
    <skincolor2>0,0,0</skincolor2>
    <skincolor3>1,1,1</skincolor3>
    <requiredpack>0x00000001</requiredpack>
    <zcorpscore>40</zcorpscore>
  </properties>
  <blocks count="2">
    <blockref>
      <blockid>0x40626000, 0xd05c53a3</blockid>
      <transform>
        <limbtype>2</limbtype>
        <musclescale>1.5</musclescale>
        <basemusclescale>0.75</basemusclescale>
        <scale>0.731111</scale>
        <position>0,-0.412345,1.19247e-8</position>
        <triangledirection>0,1.000000,-10e-7</triangledirection>
        <trianglepickorigin>0,0,0</trianglepickorigin>
        <orientation>
          <row0>1,0,0</row0>
          <row1>0,1,0</row1>
          <row2>0,0,1</row2>
        </orientation>
        <userorientation>
          <userorientation_row0>0,-1,0</userorientation_row0>
          <userorientation_row1>1,0,0</userorientation_row1>
          <userorientation_row2>0,0,16.0625</userorientation_row2>
        </userorientation>
      </transform>
      <snapped>true</snapped>
      <paintlist count="1">
        <paint>
          <paintregion>0x00000004</paintregion>
          <paintid>0x2d7df29c</paintid>
          <color1>0.1,0.2,0.3</color1>
          <color2>0.4,0.5,0.6</color2>
        </paint>
      </paintlist>
      <childlist count="2">
        <childid>1</childid>
        <childid>0</childid>
      </childlist>
      <symmetric>1</symmetric>
      <handles count="2">
        <weight channel="0xd02751de">0.5</weight>
        <weight channel="0x2e6521f4">2e-6</weight>
      </handles>
    </blockref>
    <blockref>
      <blockid>0x00000000, 0xffffffff</blockid>
      <transform>
        <scale>1</scale>
        <position>0,0,0</position>
        <triangledirection>0,1,0</triangledirection>
        <trianglepickorigin>0,0,0</trianglepickorigin>
        <orientation>
          <row0>1,0,0</row0>
          <row1>0,1,0</row1>
          <row2>0,0,1</row2>
        </orientation>
      </transform>
      <snapped>false</snapped>
    </blockref>
  </blocks></sporemodel>)";

std::string sample() {
  std::string text;
  for (const char c : kSample) text += c == '\n' ? std::string("\r\n") : std::string(1, c);
  return text;
}
Bytes bytes(std::string_view text) { return Bytes(text.begin(), text.end()); }

// The sample with the first `from` replaced by `to`.
Bytes changed(std::string_view from, std::string_view to) {
  std::string text = sample();
  const std::size_t at = text.find(from);
  CHECK(at != std::string::npos);
  return bytes(text.replace(at, from.size(), to));
}

ModelVector vec(const char* x, const char* y, const char* z) { return {ModelNumber{x}, ModelNumber{y}, ModelNumber{z}}; }

void test_read_and_write() {
  const SporeModel model = read_spore_model(bytes(sample()));
  CHECK(model.format_version == 16 && model.model_type == 0x9EA3031A && model.zcorp_score == 40);
  CHECK(model.required_pack == 1u);
  CHECK(model.skin && model.skin->effects == (std::array<std::uint32_t, 3>{1, 2, 0xFFFFFFFE}));
  CHECK(model.skin && model.skin->seeds == (std::array<std::uint32_t, 3>{1234, 0, 4294967295u}));
  CHECK(model.skin && model.skin->colors[0] == vec("0.5", "0.250000", "1") && model.skin->colors[2] == vec("1", "1", "1"));
  CHECK(model.blocks.size() == 2);

  const ModelBlock& full = model.blocks.at(0);
  CHECK(full.group == 0x40626000 && full.instance == 0xD05C53A3);
  CHECK(full.limb && full.limb->type == 2 && full.limb->muscle_scale.text == "1.5");
  CHECK(full.base_muscle_scale && full.base_muscle_scale->text == "0.75");
  CHECK(full.scale.text == "0.731111" && full.position == vec("0", "-0.412345", "1.19247e-8"));
  CHECK(full.triangle_direction == vec("0", "1.000000", "-10e-7") && full.triangle_pick_origin == vec("0", "0", "0"));
  CHECK(full.orientation == (ModelMatrix{vec("1", "0", "0"), vec("0", "1", "0"), vec("0", "0", "1")}));
  CHECK(full.user_orientation == (ModelMatrix{vec("0", "-1", "0"), vec("1", "0", "0"), vec("0", "0", "16.0625")}));
  CHECK(full.snapped && full.symmetric == 1u && full.children == (std::vector<std::uint32_t>{1, 0}));
  CHECK(full.paints.size() == 1 && full.paints.at(0).region == 4 && full.paints.at(0).id == 0x2D7DF29C);
  CHECK(full.paints.at(0).color1 == vec("0.1", "0.2", "0.3") && full.paints.at(0).color2 == vec("0.4", "0.5", "0.6"));
  CHECK(full.handles.size() == 2 && full.handles.at(0).channel == 0xD02751DE && full.handles.at(0).weight.text == "0.5");
  CHECK(full.handles.at(1).channel == 0x2E6521F4 && full.handles.at(1).weight.text == "2e-6");

  const ModelBlock& bare = model.blocks.at(1);
  CHECK(bare.group == 0 && bare.instance == 0xFFFFFFFF && bare.scale.text == "1" && !bare.snapped);
  CHECK(!bare.limb && !bare.base_muscle_scale && !bare.user_orientation && !bare.symmetric);
  CHECK(bare.paints.empty() && bare.children.empty() && bare.handles.empty());

  CHECK(write_spore_model(model) == bytes(sample()));

  // Without the optional properties.
  SporeModel plain = model;
  plain.skin.reset();
  plain.required_pack.reset();
  const Bytes written = write_spore_model(plain);
  CHECK(written.size() < sample().size() && read_spore_model(written) == plain);
}

void test_number_values() {
  CHECK(ModelNumber{"0"}.value() == 0.0f && ModelNumber{"-0.412345"}.value() == -0.412345f);
  CHECK(ModelNumber{"1.19247e-8"}.value() == 1.19247e-8f && ModelNumber{"10e-7"}.value() == 10e-7f);
  CHECK(ModelNumber{"16.0625"}.value() == 16.0625f && ModelNumber{}.value() == 0.0f);
  CHECK_THROWS(ModelNumber{"1,5"}.value(), std::invalid_argument);
}

void test_read_rejects_other_text() {
  CHECK_THROWS(read_spore_model(Bytes{}), FormatError);
  CHECK_THROWS(read_spore_model(bytes(sample() + "\r\n")), FormatError);
  CHECK_THROWS(read_spore_model(bytes(sample().substr(0, sample().size() - 1))), FormatError);
  std::string unix_lines(kSample);
  CHECK_THROWS(read_spore_model(bytes(unix_lines)), FormatError);
  CHECK_THROWS(read_spore_model(changed("<formatversion>16", "<formatversion>17")), FormatError);
  CHECK_THROWS(read_spore_model(changed("    <modeltype>", "     <modeltype>")), FormatError);  // indentation
  CHECK_THROWS(read_spore_model(changed("0x9ea3031a", "0x9EA3031A")), FormatError);
  CHECK_THROWS(read_spore_model(changed("0x9ea3031a", "0x9ea3031")), FormatError);
  CHECK_THROWS(read_spore_model(changed("<zcorpscore>40", "<zcorpscore>040")), FormatError);
  CHECK_THROWS(read_spore_model(changed("<zcorpscore>40", "<zcorpscore>-1")), FormatError);
  CHECK_THROWS(read_spore_model(changed("4294967295", "4294967296")), FormatError);
  CHECK_THROWS(read_spore_model(changed("<blocks count=\"2\">", "<blocks count=\"3\">")), FormatError);
  CHECK_THROWS(read_spore_model(changed("<blocks count=\"2\">", "<blocks count=\"1\">")), FormatError);
  CHECK_THROWS(read_spore_model(changed("<childlist count=\"2\">", "<childlist count=\"1\">")), FormatError);
  CHECK_THROWS(read_spore_model(changed("<handles count=\"2\">", "<handles count=\"4000000000\">")), FormatError);
  CHECK_THROWS(read_spore_model(changed("<snapped>true", "<snapped>TRUE")), FormatError);
  CHECK_THROWS(read_spore_model(changed("        <limbtype>2</limbtype>\r\n", "")), FormatError);  // a muscle scale alone
  CHECK_THROWS(read_spore_model(changed("      <symmetric>1</symmetric>\r\n", "      <mirrored>1</mirrored>\r\n")), FormatError);
  // Numbers in forms the game's models do not have.
  for (const char* number : {"", "-", ".5", "1.", "+1", "1e5", "1e+5", "1E-5", "1.5e-", "0x10", "1 ", "1e-99", "nan"}) {
    CHECK_THROWS(read_spore_model(changed("<scale>0.731111<", std::string("<scale>") + number + "<")), FormatError);
  }
  CHECK_THROWS(read_spore_model(changed("<position>0,-0.412345,1.19247e-8<", "<position>0,-0.412345<")), FormatError);
  CHECK_THROWS(read_spore_model(changed("<position>0,-0.412345,1.19247e-8<", "<position>0,0,0,0<")), FormatError);
  // A list with no items, which the game would presumably leave out.
  const std::string paints = sample().substr(sample().find("        <paint>"), sample().find("      </paintlist>") - sample().find("        <paint>"));
  CHECK_THROWS(read_spore_model(changed("<paintlist count=\"1\">\r\n" + paints, "<paintlist count=\"0\">\r\n")), FormatError);
}

void test_write_rejects_unrepresentable_models() {
  const SporeModel model = read_spore_model(bytes(sample()));
  SporeModel other = model;
  other.format_version = 15;
  CHECK_THROWS(write_spore_model(other), std::invalid_argument);
  other = model;
  other.blocks.clear();
  CHECK_THROWS(write_spore_model(other), std::invalid_argument);
  other = model;
  other.blocks[1].scale.text = "1.0e3";
  CHECK_THROWS(write_spore_model(other), std::invalid_argument);
  other.blocks[1].scale.text = "2.5";
  CHECK(read_spore_model(write_spore_model(other)) == other);
}

}  // namespace

int main() {
  test_read_and_write();
  test_number_values();
  test_read_rejects_other_text();
  test_write_rejects_unrepresentable_models();
  return check_result();
}
