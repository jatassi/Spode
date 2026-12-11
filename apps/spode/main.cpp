#include <iostream>

#include "spode/version.hpp"

int main() {
  std::cout << "Spode " << spode::version() << '\n';
  return 0;
}
