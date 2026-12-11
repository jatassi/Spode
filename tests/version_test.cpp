#include <iostream>
#include <string_view>

#include "spode/version.hpp"

// Usage: spode_version_test <expected version>
int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "expected one argument: the project version\n";
    return 2;
  }
  const std::string_view expected = argv[1];
  if (expected.empty() || spode::version() != expected) {
    std::cerr << "version() is '" << spode::version() << "', expected '" << expected << "'\n";
    return 1;
  }
  return 0;
}
