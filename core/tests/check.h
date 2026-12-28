#pragma once

// CHECK(cond) reports a failure and goes on; end main() with `return check_result();`.
#include <cstdio>

inline int check_failures = 0;

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            std::printf("%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond);                   \
            ++check_failures;                                                                      \
        }                                                                                          \
    } while (false)

inline int check_result() { return check_failures == 0 ? 0 : 1; }
