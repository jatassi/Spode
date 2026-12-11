#pragma once

#include <cstddef>
#include <cstdint>
#include <istream>
#include <optional>
#include <streambuf>
#include <vector>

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
