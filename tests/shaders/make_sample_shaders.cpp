// Writes hand-assembled shaders as bare bytecode files for the tests of
// spode-shader-translate. Usage: spode_make_sample_shaders <folder>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "assemble.hpp"

using namespace assemble;
using R = spode::shaders::RegisterType;

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: spode_make_sample_shaders <folder>\n";
    return 2;
  }
  const std::filesystem::path root = argv[1];
  std::filesystem::remove_all(root);
  bool ok = true;
  const auto save = [&](const std::string& name, const std::vector<std::uint8_t>& bytes) {
    std::filesystem::create_directories((root / name).parent_path());
    std::ofstream out(root / name, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    out.close();
    ok = ok && out;
  };
  // A vertex shader that passes a texture coordinate on, and a pixel shader that samples with it.
  const auto vertex = shader(vs(3, 0), {
      dcl(dst(R::kInput, 0), 0), dcl(dst(R::kInput, 1), 5, 0), dcl(dst(R::kOutput, 0), 0), dcl(dst(R::kOutput, 1), 5, 0),
      op(Opcode::kDp4, {dst(R::kOutput, 0, 0x1), src(R::kInput, 0), src(R::kConst, 0)}),
      op(Opcode::kMov, {dst(R::kOutput, 0, 0xE), src(R::kInput, 0)}),
      op(Opcode::kMov, {dst(R::kOutput, 1), src(R::kInput, 1)}),
  });
  const auto pixel = shader(ps(3, 0), {
      dcl(dst(R::kInput, 0), 5, 0), dcl(dst(R::kSampler, 0), 0, 0, 2),
      op(Opcode::kTexLd, {dst(R::kTemp, 0), src(R::kInput, 0), src(R::kSampler, 0)}),
      op(Opcode::kMul, {dst(R::kColorOut, 0), src(R::kTemp, 0), src(R::kConst, 3)}),
  });
  save("good/a.vso", vertex);
  save("good/sub/b.pso", pixel);
  save("good/sub/again.pso", pixel);   // the same shader a second time counts once
  save("good/notes.txt", {'n', 'o'});  // not a shader: skipped
  // One the translator has no rule for (dsx), and one that is not bytecode.
  save("bad/a.vso", vertex);
  save("bad/b.pso", shader(ps(3, 0), {op(Opcode::kDsX, {dst(R::kColorOut, 0), src(R::kConst, 0)})}));
  save("bad/c.pso", {1, 2, 3, 4, 5, 6, 7, 8});
  return ok ? 0 : 1;
}
