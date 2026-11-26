// Impacts in time: the lunar chronology (how many craters a surface gathers
// over its exposure), the ages it gives them, the equilibrium that caps the
// count, and the smallest crater an atmosphere lets through.
#pragma once

namespace ecumene::rock {

// Craters at least 1 km across per km2 on a surface exposed for `exposure_gyr`
// (Neukum, Ivanov & Hartmann 2001): a (exp(b t) - 1) + c t, a = 5.44e-14,
// b = 6.93, c = 8.38e-4; t clamped to [0, 4.5].
double n1_per_km2(double exposure_gyr);
// The same over the system's life: a surface exposed for `exposure_gyr` in a
// system `system_gyr` old gathers N1(4.5 - A + e) - N1(4.5 - A), the lunar
// clock's present at 4.5 Gyr (a young system is still in its heavy
// bombardment; past 4.5 Gyr the steady tail runs on). n1_per_km2(e) at A = 4.5.
double n1_exposed_per_km2(double exposure_gyr, double system_gyr);
// The equilibrium ("saturation") N(1 km) per km2: a surface gathers no more.
double saturation_n1_per_km2();
// Craters at least d_km across per km2: min(rate n1(t), saturation) d^-slope.
double craters_per_km2(double d_km, double exposure_gyr, double rate, double slope, double system_gyr = 4.5);
// The age (Myr before the present) below which a share `u` of a surface's
// craters lie, on a surface exposed for `exposure_gyr`.
double sample_age_myr(double u, double exposure_gyr, double system_gyr = 4.5);
// The smallest crater (km across) an atmosphere of `bar` lets through at
// `gravity` (m/s2): linear in its column mass, Venus's ~3 km at 92 bar; 0 without air.
double smallest_crater_km(double bar, double gravity);
// Impactors whose crater would fall between the smallest and BREAKUP_SPAN
// times it are slowed and broken up by the air (Venus: 3 to ~30 km, the
// shortfall below its rollover); the lower part of the span lands as clusters.
constexpr double BREAKUP_SPAN = 10;
// The share of craters `d_km` across the air lets through: 0 below the
// smallest, rising (smooth in log d) to 1 at BREAKUP_SPAN times it.
double air_survival_share(double d_km, double smallest_km);
// The exposure a surface's visible craters span: its own, or, once the flux
// has brought it to equilibrium, only the time since (older craters erased).
double effective_exposure_gyr(double exposure_gyr, double rate, double system_gyr = 4.5);

}   // namespace ecumene::rock
