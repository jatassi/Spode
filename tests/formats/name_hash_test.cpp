#include "spode/formats/name_hash.hpp"

#include "check.hpp"

using spode::formats::hash_name;

// The FNV-1 offset basis: nothing is hashed for an empty name.
static_assert(hash_name("") == 0x811C9DC5u);

int main() {
  // Published FNV-1 test vectors.
  CHECK(hash_name("a") == 0x050C5D7Eu);
  CHECK(hash_name("foobar") == 0x31F0B262u);
  // Names and IDs that Spore modding tools agree on.
  CHECK(hash_name("gait") == 0x25DF0112u);
  CHECK(hash_name("txt") == 0x2B6CAB5Fu);
  CHECK(hash_name("PaletteItems") == 0xD87454E6u);
  CHECK(hash_name("CivicObjects") == 0x9430ADD7u);
  // Case does not matter, but every other difference does.
  CHECK(hash_name("PALETTEITEMS") == hash_name("paletteitems"));
  CHECK(hash_name("FooBar") == 0x31F0B262u);
  CHECK(hash_name("AZ") == hash_name("az"));
  // Only letters are lowered: '@' and '[' sit on either side of A to Z.
  CHECK(hash_name("@") != hash_name("`"));
  CHECK(hash_name("[") != hash_name("{"));
  CHECK(hash_name("foobar ") != hash_name("foobar"));
  CHECK(hash_name("foo_bar") != hash_name("foo-bar"));
  return check_result();
}
