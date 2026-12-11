// Translates Direct3D 9 shaders to WGSL and reports how many translate and,
// with --compile, how many of the translations Dawn accepts in a render
// pipeline, each joined with a stand-in for the other stage.
// Shaders come from the shader packages (.smt) inside the game's *.package
// files and from files of bare bytecode (*.vso, *.pso), such as the ones
// spode-smt-roundtrip --extract writes. Identical shaders count once.
//
// Only counts are printed, and for each kind of failure the translator's or
// Dawn's own message. With --write, each translation also goes to a file in
// the given folder, named by a hash of the bytecode. A translation of one of
// the game's shaders is the game's: the folder must be outside this
// repository. Nothing is overwritten: start with an empty folder.
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "spode/formats/dbpf.hpp"
#include "spode/formats/shader_package.hpp"
#include "spode/gpu/gpu.hpp"
#include "spode/shaders/d3d9_bytecode.hpp"
#include "spode/shaders/d3d9_to_wgsl.hpp"

namespace fs = std::filesystem;
using namespace spode;
using Bytes = std::vector<std::uint8_t>;

namespace {

struct Totals {
  std::uint64_t shaders = 0, translated = 0, compiled = 0, written = 0;
  std::set<Bytes> distinct;
  std::map<std::string, std::uint64_t> versions;  // distinct shaders of each, such as "vs_3_0"
  std::map<std::string, std::uint64_t> failures;  // distinct shaders with each message
};

// A compiler message names a line and quotes it; keep the message's first line only.
std::string first_line(const std::string& text) { return text.substr(0, text.find('\n')); }

// Joins a translation with a stand-in for the other stage, which uses nothing
// of a vertex shader's outputs or supplies every input of a pixel shader.
std::string link(const gpu::Gpu& gpu, shaders::Stage stage, const shaders::Translation& translation) {
  if (stage == shaders::Stage::kVertex) {
    std::vector<std::uint32_t> locations;
    for (const auto& input : translation.vertex_inputs) locations.push_back(input.location);
    return gpu::pipeline_errors(gpu, translation.wgsl, "@fragment fn main() -> @location(0) vec4f { return vec4f(0.0); }",
                                locations);
  }
  std::string vertex = "struct Output {\n  @builtin(position) position: vec4f,\n";
  for (const auto& link : translation.links) {
    vertex += "  @location(" + std::to_string(link.location) + ") link" + std::to_string(link.location) + ": vec4f,\n";
  }
  vertex += "}\n@vertex fn main() -> Output {\n  var output: Output;\n  return output;\n}\n";
  return gpu::pipeline_errors(gpu, vertex, translation.wgsl, {});
}

struct Options {
  std::optional<gpu::Gpu> gpu;  // set by --compile
  fs::path write_to;            // set by --write
};

// FNV-1a over the bytecode, as 16 hexadecimal digits: a name that is the same in every run.
std::string hash_name(const Bytes& bytes) {
  std::uint64_t hash = 0xCBF29CE484222325u;
  for (const std::uint8_t byte : bytes) hash = (hash ^ byte) * 0x100000001B3u;
  char text[17];
  std::snprintf(text, sizeof text, "%016llx", static_cast<unsigned long long>(hash));
  return text;
}

void write(const fs::path& folder, const std::string& name, const std::string& wgsl) {
  fs::create_directories(folder);
  if (fs::exists(folder / name)) throw std::runtime_error("the output folder already holds " + name);
  std::ofstream out(folder / name, std::ios::binary);
  out << wgsl;
  out.close();
  if (!out) throw std::runtime_error("cannot write " + name);
}

void take(const Bytes& bytecode, const Options& options, Totals& totals) {
  const std::optional<gpu::Gpu>& gpu = options.gpu;
  if (bytecode.empty()) return;
  ++totals.shaders;
  if (!totals.distinct.insert(bytecode).second) return;
  try {
    const shaders::Shader shader = shaders::read_d3d9_shader(bytecode);
    ++totals.versions[std::string(shader.stage == shaders::Stage::kVertex ? "vs_" : "ps_") + std::to_string(shader.major) +
                      "_" + std::to_string(shader.minor)];
    const shaders::Translation translation = shaders::translate_to_wgsl(shader);
    ++totals.translated;
    if (!options.write_to.empty()) {
      write(options.write_to, hash_name(bytecode) + (shader.stage == shaders::Stage::kVertex ? ".vs.wgsl" : ".ps.wgsl"),
            translation.wgsl);
      ++totals.written;
    }
    if (!gpu) return;
    const std::string errors = link(*gpu, shader.stage, translation);
    if (errors.empty()) {
      ++totals.compiled;
    } else {
      ++totals.failures["compile: " + first_line(errors)];
    }
  } catch (const fs::filesystem_error& error) {
    // Its own text names the path, which must not be printed.
    ++totals.failures["the output folder: " + error.code().message()];
  } catch (const std::exception& error) {
    ++totals.failures[error.what()];
  }
}

void take_package(const fs::path& path, const Options& options, Totals& totals) {
  std::ifstream in(path, std::ios::binary);
  if (!in) throw std::runtime_error("cannot open the file");
  const formats::DbpfPackage package = formats::read_dbpf(in);
  for (const formats::DbpfEntry& entry : package.entries) {
    if (entry.key.type != formats::kSmtResourceType || entry.key.group != formats::kSmtShaderPackageGroup) continue;
    const formats::ShaderPackage shaders = formats::read_shader_package(formats::read_resource(in, entry));
    for (const formats::StandardShader& shader : shaders.standard_shaders) {
      for (const formats::StandardShaderEntry& e : shader.entries) {
        take(e.vertex_bytecode, options, totals);
        take(e.pixel_bytecode, options, totals);
      }
    }
    for (const formats::AssembledShader& shader : shaders.vertex_shaders) take(shader.bytecode, options, totals);
    for (const formats::AssembledShader& shader : shaders.pixel_shaders) take(shader.bytecode, options, totals);
  }
}

std::string extension(const fs::path& path) {
  std::string text = path.extension().string();
  std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return text;
}

// Returns false, after printing why, if the file could not be read.
bool take_file(const fs::path& path, const std::string& name, const Options& options, Totals& totals) {
  try {
    if (extension(path) == ".package") {
      take_package(path, options, totals);
    } else {
      std::ifstream in(path, std::ios::binary);
      if (!in) throw std::runtime_error("cannot open the file");
      take(Bytes{std::istreambuf_iterator<char>(in), {}}, options, totals);
    }
    return true;
  } catch (const std::exception& error) {
    // A file system error's own text names the path, which must not be printed.
    const auto* file_system = dynamic_cast<const fs::filesystem_error*>(&error);
    std::cout << "FAIL  " << name << ": " << (file_system ? file_system->code().message() : std::string(error.what())) << '\n';
    return false;
  }
}

}  // namespace

int main(int argc, char** argv) {
  int first = 1;
  bool compile = false;
  Options options;
  for (; first < argc; ++first) {
    const std::string argument = argv[first];
    if (argument == "--compile") {
      compile = true;
    } else if (argument == "--write" && first + 1 < argc) {
      options.write_to = argv[++first];
    } else {
      break;
    }
  }
  if (first >= argc || std::string(argv[first]).starts_with("--")) {
    std::cerr << "usage: spode-shader-translate [--compile] [--write <folder>] <package, bytecode file or directory>...\n"
                 "Directories are searched for *.package, *.vso and *.pso files. --compile also\n"
                 "builds a render pipeline in Dawn from each translation, on a software adapter.\n"
                 "--write puts each translation in a file under the folder, which must be outside\n"
                 "this repository and must not already hold the files.\n";
    return 2;
  }
  Totals totals;
  bool all_read = true;
  try {
    if (compile) {
      gpu::GpuOptions gpu_options;
      gpu_options.software = true;
      options.gpu = gpu::create_gpu(gpu_options);
    }
    for (int i = first; i < argc; ++i) {
      const fs::path root = argv[i];
      if (!fs::is_directory(root)) {
        all_read &= take_file(root, root.filename().string(), options, totals);
        continue;
      }
      std::vector<fs::path> found;
      for (const auto& item : fs::recursive_directory_iterator(root)) {
        const std::string kind = extension(item.path());
        if (item.is_regular_file() && (kind == ".package" || kind == ".vso" || kind == ".pso")) found.push_back(item.path());
      }
      std::sort(found.begin(), found.end());
      for (const fs::path& path : found) {
        all_read &= take_file(path, path.lexically_relative(root).generic_string(), options, totals);
      }
    }
  } catch (const fs::filesystem_error& error) {
    std::cerr << "error: " << error.code().message() << '\n';
    return 2;
  } catch (const std::exception& error) {
    std::cerr << "error: " << error.what() << '\n';
    return 2;
  }

  std::cout << "shaders: " << totals.shaders << ", distinct: " << totals.distinct.size() << '\n';
  for (const auto& [version, count] : totals.versions) std::cout << version << ": " << count << '\n';
  std::cout << "translated to WGSL: " << totals.translated << '\n';
  if (compile) std::cout << "compiled by Dawn: " << totals.compiled << '\n';
  if (!options.write_to.empty()) std::cout << "written: " << totals.written << " files\n";
  for (const auto& [message, count] : totals.failures) std::cout << "failed, " << count << " shaders: " << message << '\n';
  if (totals.shaders == 0 && all_read) {
    std::cout << "no shaders found\n";
    return 2;
  }
  const bool pass = all_read && totals.failures.empty() && totals.translated == totals.distinct.size();
  std::cout << (pass ? "RESULT: pass\n" : "RESULT: fail\n");
  return pass ? 0 : 1;
}
