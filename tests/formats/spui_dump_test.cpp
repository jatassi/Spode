#include "spode/formats/spui_dump.hpp"

#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

#include "check.hpp"
#include "spode/formats/spui_names.hpp"

using namespace spode::formats;

namespace {

using References = std::vector<SpuiReference>;

// Compares a dump with what is expected, and prints both if they differ.
void check_dump(const SpuiFile& file, const std::string& expected) {
  const std::string dump = dump_spui(file);
  CHECK(dump == expected);
  if (dump != expected) std::cerr << "--- dump\n" << dump << "--- expected\n" << expected << "---\n";
}

void test_values() {
  SpuiText looked_up;
  looked_up.localized = true;
  looked_up.table = 0x01020304;
  looked_up.instance = 0x05060708;
  SpuiProperty inner{2, std::vector<float>{0.5f}};
  SpuiFile file;
  file.objects.resize(1);
  file.objects[0].class_id = 0xAABBCCDD;
  file.objects[0].root = true;
  file.objects[0].properties = {
      {0x10, std::vector<bool>{true, false}},
      {0x11, std::vector<std::int8_t>{-2}},
      {0x12, std::vector<std::int32_t>{-70000}},
      {0x13, std::vector<std::uint8_t>{200}},
      {0x14, std::vector<std::uint32_t>{0xFF00FF00u}},
      {0x15, std::vector<float>{0.1f, -1e20f, 155.6286f}},
      {0x16, std::vector<std::array<std::int32_t, 2>>{{3, -4}}},
      {0x17, std::vector<std::array<float, 4>>{{0, 0, 800, 600}}},
      {0x18, std::vector<std::array<float, 2>>{{1.5f, 2}}},
      // Plain text, characters that need escaping, text beyond ASCII with a surrogate pair and a lone
      // surrogate, and a text that is looked up.
      {0x19, std::vector<SpuiText>{{false, 0, 0, u"Root"},
                                   {false, 0, 0, u"a\"b\\c\nd"},
                                   {false, 0, 0, u"\u00e9\u2669\U0001F600\xD800"},
                                   {false, 0, 0, u"\x1f \u07ff\u0800"},
                                   looked_up}},
      {0x1A, std::vector<float>{}},
      {0x1B, SpuiStructs{0x7A, {SpuiStruct{{inner}}, SpuiStruct{}}}},
  };
  check_dump(file,
             "images: 0, atlases: 0, hit masks: 0, objects: 1\n"
             "root object 0: class 0xaabbccdd\n"
             "  0x00000010 bool[2] = true, false\n"
             "  0x00000011 int8 = -2\n"
             "  0x00000012 int32 = -70000\n"
             "  0x00000013 uint8 = 200\n"
             "  0x00000014 uint32 = 0xff00ff00\n"
             "  0x00000015 float[3] = 0.1, -1e+20, 155.6286\n"
             "  0x00000016 point = (3, -4)\n"
             "  0x00000017 rect = (0, 0, 800, 600)\n"
             "  0x00000018 vector2 = (1.5, 2)\n"
             "  0x00000019 text[5] = \"Root\", \"a\\\"b\\\\c\\u000ad\", \"\xC3\xA9\xE2\x99\xA9\xF0\x9F\x98\x80\\ud800\", \"\\u001f \xDF\xBF\xE0\xA0\x80\", "
             "looked up in table 0x01020304, instance 0x05060708\n"
             "  0x0000001a float[0] =\n"
             "  0x0000001b struct[2] = (unknown field 0x0000007a)\n"
             "    struct 0:\n"
             "      0x00000002 float = 0.5\n"
             "    struct 1:\n");
}

// An image, an atlas and a hit mask come before the objects in the numbering of references. Object 3
// is the root; it refers to each kind of thing, to object 0 twice, and to object 1, which refers back
// to the root and on to object 0. Object 2 is referred to by nothing.
void test_tree() {
  SpuiFile file;
  file.images = {{1, 2, 3}};
  file.atlases = {{4, 5, 6}};
  file.hit_masks = {{8, 9, {1, 2, 3}}};
  file.objects.resize(4);
  file.objects[0].class_id = 0xA0;
  file.objects[1].class_id = 0xA1;
  file.objects[1].properties = {{0x20, References{{6}, {3}}}};
  file.objects[2].class_id = 0xA2;
  file.objects[3].class_id = 0xA3;
  file.objects[3].root = true;
  file.objects[3].properties = {{0x21, References{{-1}, {0}, {1}, {2}, {7}, {-2}}},
                                {0x22, References{{3}}},
                                {0x23, References{{4}, {3}}},
                                {0x24, References{}}};
  check_dump(file,
             "images: 1, atlases: 1, hit masks: 1, objects: 4\n"
             "image 0: instance 0x00000001, type 0x00000002, group 0x00000003\n"
             "atlas 0: instance 0x00000004, type 0x00000005, group 0x00000006\n"
             "hit mask 0: 8 by 9, 3 runs\n"
             "root object 3: class 0x000000a3\n"
             "  0x00000021 reference[6] =\n"
             "    nothing\n"
             "    image 0\n"
             "    atlas 0\n"
             "    hit mask 0\n"
             "    outside the file (index 7)\n"
             "    outside the file (index -2)\n"
             "  0x00000022 reference =\n"
             "    object 0: class 0x000000a0\n"
             "  0x00000023 reference[2] =\n"
             "    object 1: class 0x000000a1\n"
             "      0x00000020 reference[2] =\n"
             "        see object 3\n"
             "        see object 0\n"
             "    see object 0\n"
             "  0x00000024 reference[0] =\n"
             "apart from the roots' trees: object 2: class 0x000000a2\n");
}

// A root that an earlier root reaches is written once, in that root's tree, and still marked.
void test_root_under_root() {
  SpuiFile file;
  file.objects.resize(2);
  file.objects[0].root = file.objects[1].root = true;
  file.objects[0].properties = {{1, References{{1}}}};
  check_dump(file,
             "images: 0, atlases: 0, hit masks: 0, objects: 2\n"
             "root object 0: class 0x00000000\n"
             "  0x00000001 reference =\n"
             "    root object 1: class 0x00000000\n");
}

// Classes and properties that SporeModder FX names are shown by name: a property of the class itself,
// one of the class it builds on, one of a structure, and one the class does not have.
void test_names() {
  SpuiFile file;
  file.objects.resize(2);
  file.objects[0].class_id = 0xEEEFE2C3;
  file.objects[0].root = true;
  file.objects[0].properties = {{0xEEC1D002, std::vector<std::uint32_t>{1}},
                                {0xEEC1B001, std::vector<std::uint32_t>{2}},
                                {0xEEC1D006, SpuiStructs{0x32, {SpuiStruct{{{1, std::vector<float>{3}},
                                                                            {99, std::vector<float>{4}}}}}}},
                                {0xDEADBEEF, std::vector<std::uint32_t>{5}},
                                {0xEEC1B00B, References{{1}}}};
  file.objects[1].class_id = 0x4EC1B8D8;
  file.objects[1].properties = {{0xEEC1B006, std::vector<std::uint32_t>{6}},
                                // A structure property the class is not known to have: its values' properties stay IDs.
                                {0x12345678, SpuiStructs{0, {SpuiStruct{{{1, std::vector<float>{7}}}}}}}};
  check_dump(file,
             "images: 0, atlases: 0, hit masks: 0, objects: 2\n"
             "root object 0: Button\n"
             "  ButtonFlags uint32 = 0x00000001\n"
             "  ControlID uint32 = 0x00000002\n"
             "  CaptionBorder struct = (unknown field 0x00000032)\n"
             "    struct 0:\n"
             "      Left float = 3\n"
             "      0x00000063 float = 4\n"
             "  0xdeadbeef uint32 = 0x00000005\n"
             "  Children reference =\n"
             "    object 1: Window\n"
             "      FillColor uint32 = 0x00000006\n"
             "      0x12345678 struct = (unknown field 0x00000000)\n"
             "        struct 0:\n"
             "          0x00000001 float = 7\n");
}

// Where classes share an ID, the one objects really have is the last that is not abstract: "Window"
// and not the "WindowBase" it builds on, "Outlined Text" and not the class listed before it with the
// same ID. ID 0 marks rows that are not classes of objects.
void test_class_lookup() {
  CHECK(spui_find_class(0x4EC1B8D8) >= 0 && spui_class_name(spui_find_class(0x4EC1B8D8)) == std::string("Window"));
  CHECK(spui_find_class(0x039A721C) >= 0 &&
        spui_class_name(spui_find_class(0x039A721C)) == std::string("Outlined Text"));
  CHECK(spui_find_class(0) == -1 && spui_find_class(0x12345678) == -1);
  CHECK(spui_find_property(-1, 0xEEC1B001).name == nullptr);
  // Where a class lists a property ID twice, the last use counts: in a text edit box this ID is the
  // "BorderWidth" structure, not the plain "Borders" listed before it.
  const SpuiPropertyName border = spui_find_property(spui_find_class(0x6F42B4F0), 0x0FF11732);
  CHECK(border.name != nullptr && border.name == std::string("BorderWidth"));
  CHECK(border.struct_class >= 0 && spui_find_property(border.struct_class, 1).name == std::string("Left"));
  const SpuiPropertyName fill = spui_find_property(spui_find_class(0x0F0B8B73), 0xEEC1B006);
  CHECK(fill.name != nullptr && fill.name == std::string("BackgroundColor"));
}

// Each object refers to the next. The dump must come back, with every object in it once.
void test_long_chain() {
  SpuiFile file;
  file.objects.resize(50000);
  file.objects[0].root = true;
  for (std::int16_t i = 0; i + 1 < 30000; ++i) {
    file.objects[static_cast<std::size_t>(i)].properties = {{1, References{{static_cast<std::int16_t>(i + 1)}}}};
  }
  const std::string dump = dump_spui(file);
  std::size_t objects = 0, apart = 0;
  for (std::size_t at = 0; (at = dump.find("object ", at)) != std::string::npos; ++at) {
    objects += dump.compare(at - 4, 4, "see ") != 0 ? 1 : 0;
  }
  for (std::size_t at = 0; (at = dump.find("apart from", at)) != std::string::npos; ++at) ++apart;
  CHECK(objects == 50000);
  // The chain of 30,000 is cut into pieces no deeper than the limit; the other 20,000 stand alone.
  CHECK(apart > 20000 && apart < 20000 + 30000 / 50);
}

}  // namespace

int main() {
  test_values();
  test_tree();
  test_root_under_root();
  test_names();
  test_class_lookup();
  test_long_chain();
  return check_result();
}
