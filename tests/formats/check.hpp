#pragma once

#include <iostream>

// Minimal checks for test programs: CHECK records a failure and carries on,
// and main() returns check_result().
inline int g_failed_checks = 0;

#define CHECK(condition)                                                        \
  do {                                                                          \
    if (!(condition)) {                                                         \
      ++g_failed_checks;                                                        \
      std::cerr << __FILE__ << ':' << __LINE__ << ": failed: " #condition "\n"; \
    }                                                                           \
  } while (false)

// Passes if evaluating `expression` throws `exception`.
#define CHECK_THROWS(expression, exception)  \
  do {                                       \
    bool threw = false;                      \
    try {                                    \
      (void)(expression);                    \
    } catch (const exception&) {             \
      threw = true;                          \
    }                                        \
    CHECK(threw && #expression != nullptr);  \
  } while (false)

inline int check_result() {
  if (g_failed_checks != 0) std::cerr << g_failed_checks << " checks failed\n";
  return g_failed_checks == 0 ? 0 : 1;
}
