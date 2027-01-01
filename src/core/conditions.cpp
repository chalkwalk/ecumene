#include "core/conditions.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <limits>

#include "core/air.hpp"
#include "core/bake.hpp"
#include "core/derive.hpp"
#include "core/star.hpp"

namespace ecumene {

namespace {

uint64_t mix(uint64_t z)
{
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

// SplitMix64: the same numbers on every machine.
class Stream {
  public:
    explicit Stream(uint64_t seed) : s_(mix(seed)) {}
    double uniform()
    {
        s_ += 0x9e3779b97f4a7c15ULL;
        return double(mix(s_) >> 11) * (1.0 / 9007199254740992.0);
    }
    double uniform(double a, double b) { return a + (b - a) * uniform(); }
    double normal()
    {
        const double u = 1 - uniform(), v = uniform();
        return std::sqrt(-2 * std::log(u)) * std::cos(2 * M_PI * v);
    }

  private:
    uint64_t s_;
};

}   // namespace

double lock_chance(double year_days, bool giant)
{
    // How long tides take to stop a spin goes as the orbit's sixth power over
    // the star's mass squared, so by Kepler's law as the year's fourth, whatever
    // the star. Rock locks within a few Gyr inside ~20 days, seldom past 200;
    // some stay in a resonance, as Mercury, or are turned by their air's tides,
    // as Venus. Gas loses less to tides: a giant locks inside ~5, never past 40.
    const double sure = giant ? 5 : 20, never = giant ? 40 : 200;
    const double x = std::clamp(std::log(std::max(year_days, 1e-3) / sure) / std::log(never / sure), 0.0, 1.0);
    return (giant ? 1.0 : 0.9) * (1 - x * x * (3 - 2 * x));
}

Spin spin(const World &world)
{
    Spin p;
    p.year_days = year_days(world);
    // A giant's day: a giant's file, or a body mostly envelope whatever its
    // tables say (it is shaped as the giant with the same keys).
    const auto radius = world.numbers.find("body.radius_km");
    const bool giant = (is_giant(world) && !is_rocky(world)) ||
                       (radius != world.numbers.end() && envelope_share(world) > 0.5);

    Stream rng(uint64_t(world.seed) ^ 0x7370696EULL);   // "spin"
    const double lock_draw = rng.uniform();
    const double day_draw = rng.uniform();
    const double tilt_pick = rng.uniform(), tilt_small = rng.normal(), tilt_any = rng.uniform(0, 180);

    if (auto it = world.flags.find("body.tidally_locked"); it != world.flags.end()) {
        p.locked = it->second;
        p.locked_set = true;
    } else {
        p.locked = lock_draw < lock_chance(p.year_days, giant);
    }
    if (auto it = world.numbers.find("body.rotation_hours"); it != world.numbers.end()) {
        p.rotation_h = it->second;
        p.rotation_set = true;
    } else if (p.locked) {
        p.rotation_h = p.year_days * 24;
    } else if (giant) {
        p.rotation_h = 8 + 12 * day_draw;
    } else {
        p.rotation_h = std::exp(std::log(8.0) + (std::log(200.0) - std::log(8.0)) * day_draw);
    }
    if (auto it = world.numbers.find("body.obliquity_deg"); it != world.numbers.end()) {
        p.obliquity_deg = it->second;
        p.obliquity_set = true;
    } else if (p.locked) {
        p.obliquity_deg = 0;
    } else {
        p.obliquity_deg = tilt_pick < 0.9 ? std::min(180.0, std::abs(tilt_small * 12)) : tilt_any;
    }
    return p;
}

namespace {

constexpr double FREEZE_K = 273.15;
constexpr double SUN_WIND_MS = 11;   // Earth's wind at that bound, m/s, a little over the 10 it has (ours)
constexpr double TRIPLE_PA = 611, TRIPLE_K = 273.16;
constexpr double CRITICAL_PA = 220.6e5, CRITICAL_K = 647.1;

double damp(double bar) { return 1 / (1 + bar / 0.15); }   // how much air evens out the ground's swings
double subsolar_k(double insolation) { return 394 * std::pow(std::max(insolation, 0.0), 0.25); }   // airless

// Equator to pole, carried by the air: thin air carries less heat poleward.
double equator_to_pole_k(const World &world, double mean_k)
{
    const double h = hadley_edge_deg(spin(world).rotation_h, physical(world, "star.insolation"));
    return (surface_k_at(mean_k, h, 0) - surface_k_at(mean_k, h, 1)) *
           (1 + damp(physical(world, "composition.atmosphere_bar")));
}

}   // namespace

Conditions conditions(const World &world)
{
    const Spin sp = spin(world);
    const double S = physical(world, "star.insolation"), bar = physical(world, "composition.atmosphere_bar");
    Conditions c;
    c.mean_k = mean_surface_k(world);
    if (sp.locked) {
        c.solar_day_h = std::numeric_limits<double>::infinity();
        c.daily_swing_k = 0.75 * subsolar_k(S) * damp(bar);
    } else {
        const double orbit = 1 / (24 * sp.year_days);
        const double f = sp.obliquity_deg > 90 ? 1 / sp.rotation_h + orbit : 1 / sp.rotation_h - orbit;   // retrograde adds
        c.solar_day_h = std::abs(f) > 0 ? 1 / std::abs(f) : std::numeric_limits<double>::infinity();
        c.daily_swing_k = 0.75 * subsolar_k(S) * (1 - std::exp(-c.solar_day_h / 100)) * damp(bar);
    }
    const double drive = sp.locked ? c.daily_swing_k : equator_to_pole_k(world, c.mean_k);
    c.wind_ms = bar > 0 ? 12 * std::sqrt(std::max(drive, 0.0) / 50) / std::sqrt(1 + bar / 3) : 0;
    // No more than sunlight can keep blowing: dragging air of density rho over
    // the ground at u spends rho u^3, and Earth's winds spend about what they get.
    if (bar > 0) {
        const double rho = bar * 1e5 * gas_of(world).molar_mass * 1e-3 / (8.314 * std::max(c.mean_k, 1.0));
        c.wind_ms = std::min(c.wind_ms, SUN_WIND_MS * std::cbrt(std::max(S, 0.0) * 1.2 / rho));
    }
    const double pa = bar * 1e5;
    // Clausius-Clapeyron from 1 atm, held between the triple point (just above
    // it, water boils as it melts) and the critical point (past it, no liquid).
    c.boiling_k = pa < TRIPLE_PA ? 0
                  : pa >= CRITICAL_PA
                      ? 0
                      : std::clamp(1 / (1 / 373.15 - 8.314 * std::log(bar / 1.01325) / 40700), TRIPLE_K, CRITICAL_K);
    return c;
}

double locked_k(double mean_k, double bar, double mu, double disc)
{
    auto smooth01 = [](double x) {
        x = std::clamp(x, 0.0, 1.0);
        return x * x * (3 - 2 * x);
    };
    const double hot = smooth01((mean_k - 350) / 300), up = std::max(mu, 0.0);
    const double day_night = (0.236 + 0.114 * hot) * mean_k * (1 - 0.35 * smooth01(bar / 0.3));
    const double under_air = mean_k + day_night * mu + (0.0764 + 0.0736 * hot) * mean_k * up * up;
    const double lit = mu >= disc ? mu : mu <= -disc ? 0 : (mu + disc) * (mu + disc) / (4 * disc);
    const double bare = mean_k * std::max(1.545 * std::pow(lit, 0.25), 0.12);
    const double thin = 1 / (1 + bar / 0.02);
    return under_air + (bare - under_air) * thin;
}

double locked_spun_k(double mean_k, double bar, double wave, double lat_deg, double east_deg)
{
    auto smooth01 = [](double x) {
        x = std::clamp(x, 0.0, 1.0);
        return x * x * (3 - 2 * x);
    };
    const double lat = lat_deg * M_PI / 180, hot = smooth01((mean_k - 350) / 300);
    const double tongue = std::exp(-lat * lat / (wave * wave) - std::pow((east_deg - 70) / 50, 2));
    const double lobes = std::exp(-std::pow((std::abs(lat) - 1.2 * wave) / (0.6 * wave), 2) - std::pow((east_deg + 60) / 40, 2));
    return (0.0556 + 0.0044 * hot) * mean_k * (1 - smooth01((wave - 0.6) / 0.6)) * smooth01(bar / 0.15) * (tongue + 0.8 * lobes - 0.25) / (1 + 0.02 / std::max(bar, 1e-9));
}

double surface_k(const World &world, const Conditions &c, double lat_deg)
{
    const double h = hadley_edge_deg(spin(world).rotation_h, physical(world, "star.insolation"));
    return surface_k_at(c.mean_k, h, std::sin(lat_deg * M_PI / 180));
}

double seasonal_swing_k(const World &world, const Conditions &c, double lat_deg)
{
    const Spin sp = spin(world);
    return 2 * equator_to_pole_k(world, c.mean_k) * std::abs(std::sin(sp.obliquity_deg * M_PI / 180)) *
           std::abs(std::sin(lat_deg * M_PI / 180)) * (1 - std::exp(-sp.year_days / 60)) /
           (1 + physical(world, "composition.water") / 5);
}

bool liquid_water(const Conditions &c, double t_k) { return t_k >= FREEZE_K && t_k < c.boiling_k; }
bool water_ice(double t_k) { return t_k < FREEZE_K; }

}   // namespace ecumene
