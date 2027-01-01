#pragma once

#include "core/world.hpp"

namespace ecumene {

// How the world turns and goes round: from the file where it says, else drawn
// from the seed. The draws come in a fixed order (lock, day, tilt) whether or
// not each is set, so setting one key never changes another's draw.
struct Spin {
    double rotation_h = 24, obliquity_deg = 0, year_days = 365.25;
    bool locked = false;
    bool rotation_set = false, obliquity_set = false, locked_set = false;   // from the file, else drawn
};
Spin spin(const World &world);

// The chance tides have locked a world to its star, by its year (Earth days).
double lock_chance(double year_days, bool giant);

// A locked world's mean temperature where the sun stands mu above the horizon
// (its sine: 1 noon, 0 the terminator, -1 midnight): each place's own heat with
// no air, evened out as the air thickens. rock_surface.comp's, but for the
// spin's waves and height.
// star_disc: the star's radius over its distance, whose edge softens a bare world's sunset.
double locked_k(double mean_k, double atmosphere_bar, double mu, double star_disc = 0.0047);
// What the spin adds to it at a place, the noon point at longitude 0 (degrees, + east): a warm tongue east of noon
// along the equator and a lobe either side west of it, `wave` radians the waves' reach (rock_surface.comp's `spun`).
double locked_spun_k(double mean_k, double atmosphere_bar, double wave, double lat_deg, double east_deg);
// The surface's conditions, which every pass reads: what the light, the air,
// the day and the year make of the ground.
struct Conditions {
    double mean_k = 0;          // the world's mean surface temperature
    double solar_day_h = 0;     // sunrise to sunrise; infinity when locked
    double daily_swing_k = 0;   // day to night, at the equator
    double wind_ms = 0;         // a typical surface wind; 0 airless
    double boiling_k = 0;       // water's boiling point at the surface pressure; 0 below its triple point or past its critical one
};
Conditions conditions(const World &world);
double surface_k(const World &world, const Conditions &c, double lat_deg);          // the year's mean
double seasonal_swing_k(const World &world, const Conditions &c, double lat_deg);   // summer to winter
bool liquid_water(const Conditions &c, double t_k);                                 // 273.15 <= t < boiling
bool water_ice(double t_k);                                                         // t < 273.15

}   // namespace ecumene
