#include "rock/impacts.hpp"

#include <algorithm>
#include <cmath>

namespace ecumene::rock {

namespace {

constexpr double NEUKUM_A = 5.44e-14, NEUKUM_B = 6.93, NEUKUM_C = 8.38e-4;   // Neukum, Ivanov & Hartmann 2001
constexpr double CHRONOLOGY_MAX_GYR = 4.5;
// Gault (1970): geometric saturation N(>D) = 1.54 D^-2 per km2; real surfaces
// reach an equilibrium at a few per cent of it (Hartmann 1984: ~5%). 0.1 at 1 km.
constexpr double SATURATION_N1 = 0.1;
// Venus's smallest craters, ~3 km across (Herrick & Phillips 1994), under its
// 92 bar at 8.87 m/s2: the air's column mass sets the floor, linearly.
constexpr double VENUS_SMALLEST_KM = 3, VENUS_COLUMN = 92 / 8.87;

}   // namespace

double n1_per_km2(double exposure_gyr)
{
    const double t = std::clamp(exposure_gyr, 0.0, CHRONOLOGY_MAX_GYR);
    return NEUKUM_A * std::expm1(NEUKUM_B * t) + NEUKUM_C * t;
}

namespace {
// N1 on the lunar clock, T Gyr before its present: unclamped below 0 (the
// steady tail, for systems older than 4.5 Gyr), clamped above at 4.5.
double n1_clock(double T)
{
    T = std::min(T, CHRONOLOGY_MAX_GYR);
    return NEUKUM_A * std::expm1(NEUKUM_B * T) + NEUKUM_C * T;
}
}   // namespace

double n1_exposed_per_km2(double exposure_gyr, double system_gyr)
{
    const double A = std::max(system_gyr, 0.0), e = std::clamp(exposure_gyr, 0.0, A), now = CHRONOLOGY_MAX_GYR - A;
    return std::max(0.0, n1_clock(now + e) - n1_clock(now));
}

double saturation_n1_per_km2() { return SATURATION_N1; }

double craters_per_km2(double d_km, double exposure_gyr, double rate, double slope, double system_gyr)
{
    return std::min(std::max(rate, 0.0) * n1_exposed_per_km2(exposure_gyr, system_gyr), SATURATION_N1) *
           std::pow(d_km, -slope);
}

double sample_age_myr(double u, double exposure_gyr, double system_gyr)
{
    const double t = std::clamp(exposure_gyr, 0.0, std::max(system_gyr, 0.0)),
                 whole = n1_exposed_per_km2(t, system_gyr);
    if (whole <= 0)
        return 0;
    const double want = std::clamp(u, 0.0, 1.0) * whole;
    double lo = 0, hi = t;
    for (int i = 0; i < 50; i++) {
        const double mid = 0.5 * (lo + hi);
        (n1_exposed_per_km2(mid, system_gyr) < want ? lo : hi) = mid;
    }
    return 1000 * 0.5 * (lo + hi);
}

double smallest_crater_km(double bar, double gravity)
{
    if (bar <= 0)
        return 0;
    return VENUS_SMALLEST_KM * (bar / std::max(gravity, 0.01)) / VENUS_COLUMN;
}

double air_survival_share(double d_km, double smallest_km)
{
    if (smallest_km <= 0)
        return 1;
    if (d_km <= smallest_km)
        return 0;
    const double x = std::min(std::log(d_km / smallest_km) / std::log(BREAKUP_SPAN), 1.0);
    return x * x * (3 - 2 * x);
}

double effective_exposure_gyr(double exposure_gyr, double rate, double system_gyr)
{
    if (rate <= 0 || rate * n1_exposed_per_km2(exposure_gyr, system_gyr) <= SATURATION_N1)
        return exposure_gyr;
    double lo = 0, hi = std::min(exposure_gyr, std::max(system_gyr, 0.0));
    for (int i = 0; i < 50; i++) {
        const double mid = 0.5 * (lo + hi);
        (rate * n1_exposed_per_km2(mid, system_gyr) < SATURATION_N1 ? lo : hi) = mid;
    }
    return 0.5 * (lo + hi);
}

}   // namespace ecumene::rock
