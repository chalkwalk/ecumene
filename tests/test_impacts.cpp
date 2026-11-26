// Impacts in time (src/rock/impacts.*): the chronology, ages and the air's
// filter. On the CPU, no GPU needed.

#include <cmath>
#include <cstdio>
#include <initializer_list>

#include "check.hpp"
#include "rock/impacts.hpp"

using namespace ecumene::rock;

namespace {

// The lunar shape: N(1) ~0.058 at 4.0 Gyr, near-steady late, steep early.
void flux_shape()
{
    std::fprintf(stderr, "flux_shape: n1 at 1, 3, 3.8, 4.0, 4.2 Gyr: %.3g %.3g %.3g %.3g %.3g\n", n1_per_km2(1),
                 n1_per_km2(3), n1_per_km2(3.8), n1_per_km2(4.0), n1_per_km2(4.2));
    CHECK(std::abs(n1_per_km2(4.0) / 0.058 - 1) < 0.2);
    CHECK(n1_per_km2(3.0) / n1_per_km2(1.0) > 2 && n1_per_km2(3.0) / n1_per_km2(1.0) < 5);
    CHECK(n1_per_km2(4.2) / n1_per_km2(3.8) > 5);
}

void age_monotone()
{
    double last = -1;
    for (int k = 1; k <= 45; k++) {
        const double n = craters_per_km2(10, 0.1 * k, 1, 2);
        CHECK(n >= last);
        last = n;
    }
    CHECK(last > 0);
}

// Most of an old surface's craters come from the early bombardment.
void ages_early()
{
    int old = 0;
    bool in_range = true;
    for (int k = 0; k < 10000; k++) {
        const double a = sample_age_myr((k + 0.5) / 10000, 4.5);
        old += a > 3500;
        in_range = in_range && a >= 0 && a <= 4500;
    }
    std::fprintf(stderr, "ages_early: %d of 10000 older than 3500 Myr\n", old);
    CHECK(old > 8000);
    CHECK(in_range);
}

void age_edges()
{
    for (double t : {0.01, 10.0}) {
        const double n = craters_per_km2(10, t, 1, 2);
        std::fprintf(stderr, "age_edges: exposure %g Gyr: %.3g per km2 over 10 km\n", t, n);
        CHECK(std::isfinite(n) && n >= 0 && n <= saturation_n1_per_km2() * 1e-2 * (1 + 1e-12));
    }
}

// A saturated surface shows only the craters since its record reached
// equilibrium: the Moon's highlands since ~4.0-4.1 Gyr.
void saturated_window()
{
    const double moon = effective_exposure_gyr(4.5, 1), young = effective_exposure_gyr(1, 1);
    std::fprintf(stderr, "saturated_window: Moon %.3f Gyr, a 1 Gyr surface %.3f Gyr\n", moon, young);
    CHECK(moon > 3.9 && moon < 4.2);
    CHECK(std::abs(young - 1) < 1e-9);
    CHECK(effective_exposure_gyr(4.5, 0) == 4.5);
}

// The air's toll: none below the smallest crater, all from 10 times it.
void air_survival()
{
    CHECK(air_survival_share(2.9, 3) == 0);
    CHECK(air_survival_share(31, 3) == 1);
    const double mid = air_survival_share(9.5, 3);
    CHECK(mid > 0.2 && mid < 0.8);
    CHECK(air_survival_share(0.001, 0) == 1);
}

void air_edges()
{
    std::fprintf(stderr, "air_edges: smallest crater Venus %.3g km, Earth %.3g km, Mars %.3g km, 300 bar %.3g km\n",
                 smallest_crater_km(92, 8.87), smallest_crater_km(1, 9.81), smallest_crater_km(0.006, 3.71),
                 smallest_crater_km(300, 9.81));
    CHECK(std::abs(smallest_crater_km(92, 8.87) / 3 - 1) < 0.05);
    CHECK(smallest_crater_km(1, 9.81) > 0.01 && smallest_crater_km(1, 9.81) < 0.1);
    CHECK(smallest_crater_km(0.006, 3.71) < 0.001);
    CHECK(smallest_crater_km(0, 9.81) == 0);
    CHECK(std::isfinite(smallest_crater_km(300, 9.81)) && smallest_crater_km(300, 9.81) < 15);
}

}   // namespace

int main()
{
    flux_shape();
    age_monotone();
    ages_early();
    age_edges();
    saturated_window();
    air_survival();
    air_edges();
    return test_result("impacts");
}
