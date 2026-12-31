// A minimal test harness: CHECK records a failure and carries on; the test's
// exit status is the failure count (0 passes). Exit 77 means skipped (ctest).
#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

// Apple's shader compiler reorders and fuses sums, so results there are off in the last digits: tests that
// hold a GPU to another's exact numbers allow it a little more, and nothing else.
#ifdef __APPLE__
constexpr bool kLooseGpu = true;
#else
constexpr bool kLooseGpu = false;
#endif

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

// The first 4-byte word where a table differs from its reference by more than rounding, or -1. Each
// system's maths library rounds a sine's last digit its own way. Whole numbers must match exactly
// (read as floats, theirs are far below 1e-30). `slack`: for a table of long sums, a few
// millionths of its largest value.
inline int first_difference(const void *a, const void *b, std::size_t bytes, float slack = 1e-6f)
{
    for (std::size_t i = 0; i < bytes / 4; ++i) {
        std::uint32_t u, v;
        std::memcpy(&u, static_cast<const char *>(a) + 4 * i, 4);
        std::memcpy(&v, static_cast<const char *>(b) + 4 * i, 4);
        if (u == v)
            continue;
        float x, y;
        std::memcpy(&x, &u, 4);
        std::memcpy(&y, &v, 4);
        const bool whole = (x != 0 && std::fabs(x) < 1e-30f) || (y != 0 && std::fabs(y) < 1e-30f);
        if (whole || !(std::fabs(x - y) <= slack + 1e-5f * std::fabs(y))) {
            std::fprintf(stderr, "word %zu: %.9g, reference %.9g\n", i, double(x), double(y));
            return int(i);
        }
    }
    return -1;
}

inline int test_result(const char *name)
{
    if (g_failures)
        std::fprintf(stderr, "%s: %d failure(s)\n", name, g_failures);
    else
        std::fprintf(stderr, "%s: passed\n", name);
    return g_failures ? 1 : 0;
}
