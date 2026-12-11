#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>

#include "spode/formats/dbpf.hpp"

namespace spode::assets {

// The packages of a game install, opened to look resources up by their IDs.
//
// The game gives its packages an order of precedence for when two of them
// hold a resource with the same IDs. That order is not known here: packages
// are searched in the order of their paths, which happens to put the patch's
// package (Data/PatchData.package) before the packages it patches.
class Packages {
 public:
  // Reads the index of every file under `root`, at any depth, whose name ends
  // in ".package" in any case. Throws std::runtime_error if `root` is not a
  // folder or holds no package, and FormatError, with the file's path, if a
  // package cannot be read.
  explicit Packages(const std::filesystem::path& root);

  struct Resource {
    formats::ResourceKey key;
    // The package it came from.
    std::filesystem::path package;
    // Its bytes, decompressed.
    std::vector<std::uint8_t> bytes;
  };

  // The resource with these IDs from the first package that has one, or
  // nothing. Throws FormatError if it cannot be decompressed.
  std::optional<Resource> find(const formats::ResourceKey& key) const;

  // The groups that hold a resource of this type and instance, each once, in
  // the order the packages give them.
  std::vector<std::uint32_t> groups_of(std::uint32_t type, std::uint32_t instance) const;

 private:
  struct Package {
    std::filesystem::path path;
    formats::DbpfPackage index;
  };
  std::vector<Package> packages_;
};

}  // namespace spode::assets
