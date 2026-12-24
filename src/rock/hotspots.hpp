#pragma once

// Hotspots under moving plates: a plume that stays put burns volcanoes
// through the plate passing over it, one after another, and the plate carries
// each away as it sinks and wears: a chain, young at one end (Hawaii).

#include <cstdint>
#include <vector>

#include "rock/plates.hpp"
#include "rock/state.hpp"

namespace ecumene::rock {

struct Seamount {
    Vec3 c;                // where it stands today
    int hotspot = 0;
    double age_myr = 0;    // since it erupted, before the history's end
    double peak_km = 0;    // over the floor, as it was built
    double radius_rad = 0;
};

// The chains on the ocean floor today, from `span_myr` of hotspots: about as
// many plumes for the world's area as Earth's great ones, unlike in strength.
// None under a continent, whose thick crust they seldom pierce.
std::vector<Seamount> hotspot_trails(const Plates &p, const Grid &g, uint32_t seed, double continents, double gravity,
                                     double span_myr);

// Uplift, km/Myr, over [t, t + dt) of a history `span_myr` long: a volcano's
// growth, then its sinking as the plate bends under it and leaves the plume's
// warm swell. Added to `u`.
void hotspot_uplift(const Grid &g, const std::vector<Seamount> &s, double t_myr, double dt_myr, double span_myr,
                    std::vector<float> &u);

// Their basalt in the rock state (the history's clock).
void hotspot_basalt(const Grid &g, const std::vector<Seamount> &s, double span_myr, RockState &state);

}   // namespace ecumene::rock
