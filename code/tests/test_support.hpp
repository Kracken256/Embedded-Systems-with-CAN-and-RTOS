// Test harness shared by every executable. Header-only and deliberately small:
// the tests link against the same headers the chapters use, nothing else.
#pragma once

#include <cstdio>

namespace embedded::test {

inline int failures = 0;

inline void report(const char* expression, const char* file, int line) {
  std::fprintf(stderr, "%s:%d: check failed: %s\n", file, line, expression);
  ++failures;
}

inline int finish(const char* name) {
  if (failures == 0) {
    std::printf("%s: ok\n", name);
    return 0;
  }
  std::fprintf(stderr, "%s: %d failure(s)\n", name, failures);
  return 1;
}

}  // namespace embedded::test

#define CHECK(expression)                                     \
  do {                                                        \
    if (!(expression)) {                                      \
      ::embedded::test::report(#expression, __FILE__, __LINE__); \
    }                                                         \
  } while (false)
