#pragma once

#include <stdexcept>

namespace spode::formats {

// Thrown when a file does not follow the format a reader expects.
class FormatError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

}  // namespace spode::formats
