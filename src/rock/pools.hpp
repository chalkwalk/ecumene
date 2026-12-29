// Lakes on a world whose water is too little to join into a sea
// (docs/superpowers/specs/2026-12-28-cold-hazy-worlds-design.md). Between its
// basins water passes only through the air, so each fills until its lake
// loses what its catchment, and its neighbours' overflow, bring.
#pragma once

#include <vector>

#include "rock/landscape.hpp"

namespace ecumene::rock {

constexpr double POOLS_UNDER = 0.1;   // of the world: a sea over less than this isn't one sea but lakes (ours)
constexpr float NO_POOL = -1e30f;

struct Pools {
    std::vector<float> level_km;   // the water's surface over each texel; NO_POOL where it is dry
    double wetness = 0;            // the air's: what the rain given is times, for the lakes to hold the water given
    double share = 0;              // of the world, under them
    double held_km3 = 0;
};

// `rain` and `loss` are each texel's rain and what open water there would
// evaporate, a year, in one unit.
Pools pool_lakes(const Grid &g, const std::vector<float> &h, const std::vector<float> &rain, const std::vector<float> &loss, double water_km);

// The same on ground that dissolves in what rains on it, as limestone does and
// as Titan's organics may (Cornet et al. 2015: 100 m hollows within tens of
// millions of years by its poles, hundreds of millions nearer its equator).
// Lowers `h` into closed hollows of up to `deep_km`, by how much each place's
// ground sheds, and answers with their lakes.
Pools dissolve_hollows(const Grid &g, std::vector<float> &h, const std::vector<float> &rain, const std::vector<float> &loss, double water_km, double deep_km,
                       uint32_t seed);

}   // namespace ecumene::rock
