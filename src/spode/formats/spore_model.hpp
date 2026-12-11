#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace spode::formats {

// The model of a creation (a creature, cell, building, vehicle, spaceship or
// flora): the XML text that follows the header in a creation's data (see
// creation_data.hpp). It lists the creation's blocks, which are its parts, and
// where each one sits. Adventures carry a binary model instead, which is not
// read here.
//
// The layout was worked out from the 2,529 XML models in the original game's
// packages, which all have one shape: the same elements in the same order with
// the same line breaks and indentation. The fields below are named after the
// file's elements. What a field means is not confirmed unless a comment says
// so; in particular the meaning of the model type, the paint regions, the limb
// types and the handle channels is not known.

// A number as the file writes it, such as "0", "-0.337595", "1.000000" or
// "1.19247e-8". The text is kept because the rule the game uses to write a
// number is not known: it is neither the shortest text nor a fixed number of
// digits. So a number that
// was read is written back as it was, and a new number may be written in any
// accepted form, though not necessarily in the one the game would choose.
struct ModelNumber {
  // Digits, optionally with a leading "-", a fraction after a ".", and an
  // exponent of the form "e-" and digits. The models hold no other form. The
  // number must also fit a float: "1e-99" is refused.
  std::string text = "0";
  // The float nearest to the text. Whether the game reads the text to the
  // same float is not confirmed.
  float value() const;
  bool operator==(const ModelNumber&) const = default;
};

using ModelVector = std::array<ModelNumber, 3>;
using ModelMatrix = std::array<ModelVector, 3>;  // row0, row1, row2

// <paint>: how one region of a block is painted.
struct ModelPaint {
  std::uint32_t region = 0;  // paintregion
  std::uint32_t id = 0;      // paintid
  ModelVector color1, color2;
  bool operator==(const ModelPaint&) const = default;
};

// <weight channel="...">: one of a block's handles.
struct ModelHandle {
  std::uint32_t channel = 0;
  ModelNumber weight;
  bool operator==(const ModelHandle&) const = default;
};

// <limbtype> and <musclescale>, which a block has both of or neither.
struct ModelLimb {
  std::uint32_t type = 0;  // 0, 1 or 2 in the game's models
  ModelNumber muscle_scale;
  bool operator==(const ModelLimb&) const = default;
};

// <blockref>: one part and its placement.
struct ModelBlock {
  // blockid: two numbers. They look like the group and instance of the
  // part's resource, which is not confirmed here.
  std::uint32_t group = 0;
  std::uint32_t instance = 0;
  // The <transform> element's children, in file order.
  std::optional<ModelLimb> limb;
  std::optional<ModelNumber> base_muscle_scale;
  ModelNumber scale;
  ModelVector position;
  ModelVector triangle_direction;
  ModelVector triangle_pick_origin;  // 0,0,0 in every model in the game's packages
  ModelMatrix orientation;
  std::optional<ModelMatrix> user_orientation;
  // The rest of the block, in file order. The writer leaves an empty list out
  // of the file. No model in the game's packages has a list with a count of
  // 0, so how the game writes an empty list is not known.
  bool snapped = false;
  std::vector<ModelPaint> paints;       // paintlist
  // childlist and symmetric. Every value in the game's models is below the
  // model's block count, which fits positions in SporeModel::blocks; that
  // reading is not confirmed.
  std::vector<std::uint32_t> children;
  std::optional<std::uint32_t> symmetric;
  std::vector<ModelHandle> handles;
  bool operator==(const ModelBlock&) const = default;
};

// The skin fields of <properties>, which a model has all of or none of.
struct ModelSkin {
  std::array<std::uint32_t, 3> effects{};  // skineffect1 to skineffect3
  std::array<std::uint32_t, 3> seeds{};    // skineffectseed1 to skineffectseed3
  ModelMatrix colors;                      // skincolor1 to skincolor3
  bool operator==(const ModelSkin&) const = default;
};

struct SporeModel {
  // formatversion. Only 16 is read or written: no other version is in the
  // game's packages.
  std::uint32_t format_version = 16;
  std::uint32_t model_type = 0;  // modeltype
  std::optional<ModelSkin> skin;
  std::optional<std::uint32_t> required_pack;  // requiredpack; one model in the game's packages has it
  std::uint32_t zcorp_score = 0;               // zcorpscore
  std::vector<ModelBlock> blocks;
  bool operator==(const SporeModel&) const = default;
};

// Reads a model. It accepts only what write_spore_model() reproduces byte for
// byte and throws FormatError for anything else: other elements, another
// order, other white space, a count that does not match its list, a number in
// another form. A model with no blocks is also refused, because no file shows
// how the game writes one.
SporeModel read_spore_model(std::span<const std::uint8_t> xml);

// Writes a model. Throws std::invalid_argument if it cannot be represented: a
// format version other than 16, no blocks, or a number whose text is not in
// the form ModelNumber describes.
std::vector<std::uint8_t> write_spore_model(const SporeModel& model);

}  // namespace spode::formats
