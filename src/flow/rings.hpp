// A giant's ring, from physics: fluid_advect's tools/rings.py (6f601ac),
// lifted draw for draw (its Python random stream, pyrandom.hpp), so the same
// description gives the same texture. Extent inside the Roche limit, ice by
// temperature, darkening with age, gaps and density waves at moons'
// resonances, lanes cut by moonlets, ringlets, dust rings, arcs, and spokes
// near synchronous orbit (DESIGN.md §6.5).
#pragma once

#include <vector>

#include "flow/giant.hpp"

namespace ecumene::flow {

struct RingMoon {
    double radius;   // planet radii
    double mass;     // over the planet's
};

struct Ring {
    int size = 0;              // texels a side: radius across, azimuth down; 0: no ring
    std::vector<unsigned char> rgba;   // 8-bit sRGB albedo, cover 1 - exp(-tau); rows by azimuth from -pi
    double window_inner = 0, window_outer = 0;   // the radii the texture spans, planet radii
    double inner = 0, outer = 0;                 // the ring's own edges
    double roche = 0, ice = 0;
    std::vector<RingMoon> moons;                 // outside the ring, heaviest first
};

// The ring a description gives (giant.rings = 1), or none. rings.py's make().
Ring make_ring(const GiantDescription &d);

}   // namespace ecumene::flow
