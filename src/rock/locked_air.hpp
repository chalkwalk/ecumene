// The steady wind of a world that keeps one face to its star: air heated at
// noon rises, blows out aloft to the night, sinks there and comes back along the
// ground, all of it turned by the spin (Matsuno 1966; Gill 1980). DESIGN.md §6.2.
#pragma once

#include <vector>

#include "core/cube.hpp"

namespace ecumene::rock {

struct LockedAirInput {
    double radius_km = 6371, rotation_h = 240;
    double insolation = 1, bar = 1;   // over Earth's; at the surface
};

struct LockedAir {
    int n = 0;                  // cells a face edge
    std::vector<float> aloft;   // four a cell: xyz the wind aloft, m/s (the ground's blows the other way); w the air rising (+) or sinking, over what noon's heat would raise with no spin
    std::vector<float> rain;    // one a cell: a year's, on rock_surface.comp's scale, its mean the same at any spin
    double rise_per_day = 0;    // w = 1 as a rate: the air a day's rising takes off, over the air there is
    double fastest_ms = 0;
};

constexpr double WAVE_M_S = 50;   // the tropics' gravity waves, which spread a locked world's heat

// How far those waves reach from the equator before the spin turns them, radians.
double wave_reach(double radius_km, double rotation_h);
// 1 on a world whose spin shapes its winds (storm belts, a fast equator), 0 on one too slow: as its ground's warmth has it (rock_surface.comp).
double spin_rules(double wave);
LockedAir locked_air(const LockedAirInput &in, int n);

}   // namespace ecumene::rock
