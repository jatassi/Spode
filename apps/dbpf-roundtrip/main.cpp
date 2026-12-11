// Checks that DBPF packages survive a round trip: each package is read, written
// back from what was read, and compared byte for byte with the original. Every
// resource is also decompressed. Resources keep their stored (compressed) bytes
// and their place in the file, and stretches of the file that no entry refers
// to are carried over as they are. Prints one line per package and a summary;
// only file names are printed, never the directories they were found in.
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <streambuf>
#include <string>
#include <vector>

#include "spode/formats/dbpf.hpp"
#include "spode/formats/format_error.hpp"
#include "spode/formats/refpack.hpp"

namespace fs = std::filesystem;
using namespace spode::formats;

namespace {

// A write-only stream buffer that compares what is written with a file and
// remembers where the two first differ.
class CompareBuffer : public std::streambuf {
 public:
  explicit CompareBuffer(std::istream& expected) : expected_(expected) {}
  std::uint64_t written() const { return written_; }
  const std::optional<std::uint64_t>& first_difference() const { return first_difference_; }

 protected:
  int_type overflow(int_type c) override {
    if (traits_type::eq_int_type(c, traits_type::eof())) return traits_type::not_eof(c);
    const char byte = traits_type::to_char_type(c);
    xsputn(&byte, 1);
    return c;
  }
  std::streamsize xsputn(const char* data, std::streamsize count) override {
    std::vector<char> original(static_cast<std::size_t>(count));
    expected_.read(original.data(), count);
    const auto got = static_cast<std::size_t>(expected_.gcount());
    for (std::size_t i = 0; i < original.size() && !first_difference_; ++i) {
      if (i >= got || original[i] != data[i]) first_difference_ = written_ + i;
    }
    written_ += static_cast<std::uint64_t>(count);
    return count;
  }

 private:
  std::istream& expected_;
  std::uint64_t written_ = 0;
  std::optional<std::uint64_t> first_difference_;
};

struct Totals {
  std::uint64_t packages = 0, identical = 0, entries = 0, compressed = 0, bad_resources = 0;
  std::uint64_t raw_size_mismatches = 0, recompressed_identical = 0, unused_bytes = 0, packages_with_unused = 0;
  std::map<std::string, std::uint64_t> kinds;          // magic and versions
  std::map<std::uint32_t, std::uint64_t> index_flags;  // packages by index flags
  std::map<unsigned, std::uint64_t> refpack_flags;     // compressed resources by first byte
};

// Prints how a package is laid out: where the index is, and the gaps, overlaps
// and ordering of the resources' stored bytes.
void print_layout(std::istream& in, const DbpfPackage& package, std::uint64_t file_size) {
  struct Segment {
    std::uint64_t offset, size;
    bool is_index;
  };
  std::vector<Segment> segments = {{package.index_offset, package.index_size, true}};
  std::uint64_t descents = 0, empty = 0;
  for (std::size_t i = 0; i < package.entries.size(); ++i) {
    const DbpfEntry& entry = package.entries[i];
    segments.push_back({entry.offset, entry.stored_size, false});
    if (i > 0 && entry.offset < package.entries[i - 1].offset) ++descents;
    if (entry.stored_size == 0) ++empty;
  }
  std::stable_sort(segments.begin(), segments.end(),
                   [](const Segment& a, const Segment& b) { return a.offset < b.offset; });
  std::uint64_t cursor = package.wide ? kDbbfHeaderSize : kDbpfHeaderSize;
  std::uint64_t gaps = 0, gap_bytes = 0, gap_nonzero = 0, overlaps = 0, index_rank = 0;
  std::string first_gaps;
  const auto note_gap = [&](std::uint64_t from, std::uint64_t to) {
    if (++gaps <= 4) first_gaps += " " + std::to_string(from) + "+" + std::to_string(to - from);
    gap_bytes += to - from;
    std::vector<char> bytes(static_cast<std::size_t>(std::min<std::uint64_t>(to - from, 1 << 20)));
    in.clear();
    in.seekg(static_cast<std::streamoff>(from));
    for (std::uint64_t left = to - from; left > 0 && in;) {
      in.read(bytes.data(), static_cast<std::streamsize>(std::min<std::uint64_t>(left, bytes.size())));
      const auto got = static_cast<std::size_t>(in.gcount());
      if (got == 0) break;
      gap_nonzero += static_cast<std::uint64_t>(std::count_if(bytes.begin(), bytes.begin() + got, [](char c) { return c != 0; }));
      left -= got;
    }
  };
  for (std::size_t i = 0; i < segments.size(); ++i) {
    const Segment& segment = segments[i];
    if (segment.is_index) index_rank = i;
    if (segment.offset > cursor) note_gap(cursor, std::min(segment.offset, file_size));
    if (segment.offset < cursor && segment.size > 0) ++overlaps;
    cursor = std::max(cursor, segment.offset + segment.size);
  }
  if (file_size > cursor) note_gap(cursor, file_size);
  std::cout << "      layout: file " << file_size << " bytes; index " << package.index_offset << "+" << package.index_size
            << ", segment " << index_rank + 1 << " of " << segments.size() << " by offset; entries below the previous entry's offset: "
            << descents << "; empty entries: " << empty << "; overlaps: " << overlaps << "; gaps: " << gaps << " (" << gap_bytes
            << " bytes, " << gap_nonzero << " nonzero)";
  if (gaps > 0) std::cout << "; first gaps (offset+size):" << first_gaps;
  std::cout << '\n';
}

// Returns true if the package round-trips and all its resources decode.
bool check_package(const fs::path& path, const std::string& name, bool recompress, bool layout, Totals& totals) {
  ++totals.packages;
  std::uint64_t entries = 0, bad_resources = 0, unused_bytes = 0;
  std::string problem;
  std::optional<DbpfPackage> as_read;
  std::uint64_t size_as_read = 0;
  try {
    std::ifstream in(path, std::ios::binary), original(path, std::ios::binary);
    if (!in || !original) throw std::runtime_error("cannot open the file");
    DbpfPackage package = read_dbpf(in);
    entries = package.entries.size();
    const std::uint64_t file_size = fs::file_size(path);
    if (layout) {
      as_read = package;
      size_as_read = file_size;
    }
    ++totals.kinds[std::string(package.wide ? "DBBF " : "DBPF ") + std::to_string(package.major_version) + "." +
                   std::to_string(package.minor_version) + ", index " + std::to_string(package.index_major_version) +
                   "." + std::to_string(package.index_minor_version)];
    ++totals.index_flags[package.index_flags];

    CompareBuffer buffer(original);
    std::ostream out(&buffer);
    const auto unused = [&](std::uint64_t offset, std::uint64_t size) {
      unused_bytes += size;
      DbpfEntry stretch;
      stretch.offset = offset;
      stretch.stored_size = static_cast<std::uint32_t>(size);
      return read_stored(in, stretch);
    };
    const auto stored = [&](std::size_t i) {
      const DbpfEntry& entry = package.entries[i];
      std::vector<std::uint8_t> stored = read_stored(in, entry);
      if (entry.compression == kDbpfStoredRefPack) {
        ++totals.compressed;
        if (!stored.empty()) ++totals.refpack_flags[stored[0]];
      } else if (entry.compression == kDbpfStoredRaw && entry.stored_size != entry.memory_size) {
        ++totals.raw_size_mismatches;
      }
      try {
        const std::vector<std::uint8_t> data = read_resource(in, entry);
        if (recompress && entry.compression == kDbpfStoredRefPack && data.size() <= kRefPackMaxInput &&
            refpack_compress(data) == stored) {
          ++totals.recompressed_identical;
        }
      } catch (const FormatError&) {
        ++bad_resources;
      }
      return stored;
    };
    write_dbpf_in_place(out, package, stored, unused);
    if (buffer.first_difference()) {
      problem = "first difference at offset " + std::to_string(*buffer.first_difference());
    } else if (buffer.written() != file_size) {
      problem = "wrote " + std::to_string(buffer.written()) + " bytes, the file has " + std::to_string(file_size);
    }
  } catch (const std::exception& error) {
    problem = error.what();
  }
  totals.entries += entries;
  totals.bad_resources += bad_resources;
  if (problem.empty()) ++totals.identical;
  totals.unused_bytes += unused_bytes;
  if (unused_bytes > 0) ++totals.packages_with_unused;
  if (bad_resources > 0) {
    if (!problem.empty()) problem += "; ";
    problem += std::to_string(bad_resources) + " resources fail to decode";
  }
  std::cout << (problem.empty() ? "ok    " : "FAIL  ") << name << ": " << entries << " entries";
  if (unused_bytes > 0) std::cout << ", " << unused_bytes << " unused bytes";
  if (!problem.empty()) std::cout << "; " << problem;
  std::cout << '\n';
  if (as_read) {
    std::ifstream in(path, std::ios::binary);
    print_layout(in, *as_read, size_as_read);
  }
  return problem.empty();
}

bool is_package(const fs::path& path) {
  std::string extension = path.extension().string();
  std::transform(extension.begin(), extension.end(), extension.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return extension == ".package";
}

}  // namespace

int main(int argc, char** argv) {
  bool recompress = false, layout = false;
  std::vector<fs::path> roots;
  for (int i = 1; i < argc; ++i) {
    if (std::string(argv[i]) == "--recompress") {
      recompress = true;
    } else if (std::string(argv[i]) == "--layout") {
      layout = true;
    } else {
      roots.emplace_back(argv[i]);
    }
  }
  if (roots.empty()) {
    std::cerr << "usage: spode-dbpf-roundtrip [--recompress] [--layout] <package or directory>...\n"
                 "Directories are searched for *.package files. --recompress also counts the\n"
                 "resources that Spode's RefPack encoder compresses to the original bytes.\n"
                 "--layout also prints where each package keeps its index and resources.\n";
    return 2;
  }

  Totals totals;
  bool all_ok = true;
  try {
    for (const fs::path& root : roots) {
      if (!fs::is_directory(root)) {
        all_ok &= check_package(root, root.filename().string(), recompress, layout, totals);
        continue;
      }
      std::vector<fs::path> found;
      for (const auto& item : fs::recursive_directory_iterator(root)) {
        if (item.is_regular_file() && is_package(item.path())) found.push_back(item.path());
      }
      std::sort(found.begin(), found.end());
      for (const fs::path& path : found) {
        all_ok &= check_package(path, path.lexically_relative(root).generic_string(), recompress, layout, totals);
      }
    }
  } catch (const fs::filesystem_error& error) {
    std::cerr << "error: " << error.code().message() << '\n';
    return 2;
  }

  std::cout << "\npackages: " << totals.packages << ", byte-identical after rewrite: " << totals.identical << '\n'
            << "entries: " << totals.entries << ", compressed: " << totals.compressed
            << ", failed to decode: " << totals.bad_resources << '\n'
            << "uncompressed entries whose stored and memory sizes differ: " << totals.raw_size_mismatches << '\n'
            << "bytes no entry refers to, carried over as they are: " << totals.unused_bytes << " in "
            << totals.packages_with_unused << " packages\n";
  if (recompress) std::cout << "compressed entries Spode recompresses identically: " << totals.recompressed_identical << '\n';
  for (const auto& [kind, count] : totals.kinds) std::cout << "format " << kind << ": " << count << " packages\n";
  for (const auto& [flags, count] : totals.index_flags) std::cout << "index flags " << flags << ": " << count << " packages\n";
  std::cout << std::hex;
  for (const auto& [flags, count] : totals.refpack_flags) {
    std::cout << "RefPack first byte 0x" << flags << ": " << std::dec << count << " entries\n" << std::hex;
  }
  if (totals.packages == 0) {
    std::cout << "no packages found\n";
    return 2;
  }
  std::cout << (all_ok ? "RESULT: pass\n" : "RESULT: fail\n");
  return all_ok ? 0 : 1;
}
