#include "spode/assets/packages.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <stdexcept>
#include <string>

#include "spode/formats/format_error.hpp"

namespace spode::assets {

Packages::Packages(const std::filesystem::path& root) {
  if (!std::filesystem::is_directory(root)) throw std::runtime_error(root.string() + " is not a folder");
  std::vector<std::filesystem::path> paths;
  for (const std::filesystem::directory_entry& entry : std::filesystem::recursive_directory_iterator(root)) {
    std::string extension = entry.path().extension().string();
    for (char& c : extension) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (entry.is_regular_file() && extension == ".package") paths.push_back(entry.path());
  }
  if (paths.empty()) throw std::runtime_error("there is no .package file under " + root.string());
  std::sort(paths.begin(), paths.end(), [](const std::filesystem::path& a, const std::filesystem::path& b) {
    return a.generic_string() < b.generic_string();
  });
  for (const std::filesystem::path& path : paths) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open " + path.string());
    try {
      packages_.push_back({path, formats::read_dbpf(in)});
    } catch (const formats::FormatError& error) {
      throw formats::FormatError(path.string() + ": " + error.what());
    }
  }
}

std::optional<Packages::Resource> Packages::find(const formats::ResourceKey& key) const {
  for (const Package& package : packages_) {
    for (const formats::DbpfEntry& entry : package.index.entries) {
      if (entry.key != key) continue;
      std::ifstream in(package.path, std::ios::binary);
      if (!in) throw std::runtime_error("cannot open " + package.path.string());
      try {
        return Resource{key, package.path, formats::read_resource(in, entry)};
      } catch (const formats::FormatError& error) {
        throw formats::FormatError(package.path.string() + ": " + error.what());
      }
    }
  }
  return std::nullopt;
}

std::vector<std::uint32_t> Packages::groups_of(std::uint32_t type, std::uint32_t instance) const {
  std::vector<std::uint32_t> groups;
  for (const Package& package : packages_) {
    for (const formats::DbpfEntry& entry : package.index.entries) {
      if (entry.key.type != type || entry.key.instance != instance) continue;
      if (std::find(groups.begin(), groups.end(), entry.key.group) == groups.end()) groups.push_back(entry.key.group);
    }
  }
  return groups;
}

}  // namespace spode::assets
