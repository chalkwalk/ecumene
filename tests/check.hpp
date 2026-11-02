// A minimal test harness: CHECK records a failure and carries on; the test's
// exit status is the failure count (0 passes). Exit 77 means skipped (ctest).
#pragma once

#include <cstdio>

inline int g_failures = 0;

#define CHECK(cond)                                                                   \
    do {                                                                              \
        if (!(cond)) {                                                                \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                                             \
        }                                                                             \
    } while (0)

#define CHECK_NEAR(a, b, tol)                                                                           \
    do {                                                                                                \
        double a_ = (a), b_ = (b);                                                                      \
        if (!(a_ - b_ <= (tol) && b_ - a_ <= (tol))) {                                                  \
            std::fprintf(stderr, "%s:%d: CHECK_NEAR failed: %s = %.9g, %s = %.9g\n", __FILE__, __LINE__, #a, \
                         a_, #b, b_);                                                                   \
            ++g_failures;                                                                               \
        }                                                                                               \
    } while (0)

inline int test_result(const char *name)
{
    if (g_failures)
        std::fprintf(stderr, "%s: %d failure(s)\n", name, g_failures);
    else
        std::fprintf(stderr, "%s: passed\n", name);
    return g_failures ? 1 : 0;
}
