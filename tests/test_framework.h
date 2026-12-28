#pragma once

#include <cstdio>

namespace yunhan::test {

inline int checks = 0;
inline int failures = 0;

inline void report_failure(const char* file, int line, const char* expr) {
  ++failures;
  std::fprintf(stderr, "%s:%d: FAILED: %s\n", file, line, expr);
}

inline int summary(const char* name) {
  std::fprintf(stderr, "[%s] %d checks, %d failures\n", name, checks, failures);
  return failures == 0 ? 0 : 1;
}

}  // namespace yunhan::test

#define YH_EXPECT_TRUE(expr)                                    \
  do {                                                          \
    ++::yunhan::test::checks;                                   \
    if (!(expr)) {                                              \
      ::yunhan::test::report_failure(__FILE__, __LINE__, #expr); \
    }                                                           \
  } while (false)

#define YH_EXPECT_EQ(a, b)                                               \
  do {                                                                   \
    ++::yunhan::test::checks;                                            \
    const auto& yh_a = (a);                                              \
    const auto& yh_b = (b);                                              \
    if (!(yh_a == yh_b)) {                                               \
      ::yunhan::test::report_failure(__FILE__, __LINE__, #a " == " #b); \
    }                                                                    \
  } while (false)
