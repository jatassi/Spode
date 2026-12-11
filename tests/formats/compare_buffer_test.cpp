#include "compare_buffer.hpp"

#include <ostream>
#include <sstream>
#include <string>

#include "check.hpp"

namespace {

// Writes `written` in the given pieces against a file holding `original`.
CompareBuffer compare(const std::string& original, const std::vector<std::string>& written, std::istringstream& in) {
  in.clear();
  in.str(original);
  CompareBuffer buffer(in);
  std::ostream out(&buffer);
  for (const std::string& piece : written) out.write(piece.data(), static_cast<std::streamsize>(piece.size()));
  out.put('!');  // a single character takes the other path into the buffer
  return buffer;
}

}  // namespace

int main() {
  std::istringstream in;
  // The same bytes, in one piece or several.
  CHECK(!compare("hello world!", {"hello world"}, in).first_difference());
  CHECK(!compare("hello world!", {"hel", "", "lo wor", "ld"}, in).first_difference());
  CHECK(compare("hello world!", {"hello", " world"}, in).written() == 12);
  // A differing byte is reported at its offset, wherever it falls in a piece.
  CHECK(compare("hello world!", {"jello world"}, in).first_difference() == 0u);
  CHECK(compare("hello world!", {"hello", " wOrld"}, in).first_difference() == 7u);
  CHECK(compare("hello world!", {"hello", " worlD"}, in).first_difference() == 10u);
  CHECK(compare("hello world?", {"hello world"}, in).first_difference() == 11u);
  // Only the first difference is kept.
  CHECK(compare("hello world!", {"hEllo", " wOrld"}, in).first_difference() == 1u);
  // Writing past the end of the original differs where the original ends.
  CHECK(compare("hello", {"hello world"}, in).first_difference() == 5u);
  CHECK(compare("", {"a"}, in).first_difference() == 0u);
  // A longer original is not a difference in what was written; written() shows it is shorter.
  const CompareBuffer shorter = compare("hello world! and more", {"hello world"}, in);
  CHECK(!shorter.first_difference() && shorter.written() == 12);
  return check_result();
}
