#pragma once

// The landscape's grid and time step: rivers that cut and fill, slopes that
// wear back, on the CPU over a cube-sphere grid. The history (history.cpp)
// runs it for many steps; the tests run it alone.

#include <cstdint>
#include <vector>

#include "core/cube.hpp"

namespace ecumene::rock {

// n texels a face edge; texel t = (face * n + j) * n + i, as the bakes lay them out.
struct Grid {
    int n = 0;
    double radius_km = 0;
    std::vector<Vec3> dir;          // each texel's centre, a unit vector
    std::vector<double> area_km2;   // each texel's area
    std::vector<uint32_t> nb;       // 8 neighbours a texel; a corner texel's last is repeated
    std::vector<uint8_t> nbn;       // how many of them are distinct (7 or 8)
};

Grid make_grid(int n, double radius_km);

// The texel's distinct neighbours into `out`; returns how many (8, or 7 at a corner).
int neighbours(const Grid &g, uint32_t t, uint32_t out[8]);

// The straight-line distance between two texel centres, km.
double chord_km(const Grid &g, uint32_t a, uint32_t b);

struct Routing {
    std::vector<uint32_t> receiver;    // where each texel drains; itself at an outlet
    std::vector<uint32_t> order;       // every texel after its receiver
    std::vector<double> wet_km2;       // rain times area, gathered down the tree
    std::vector<double> lake_level;    // the water surface over a texel, km; -inf where there is none
    double to_sea_km3 = 0;             // set by step(): sediment that left: down with the deep floor, or with no sea to hold it
};

// Descent, with closed basins joined into one tree by their spill passes
// (Cordonnier et al. 2019). Texels below `sea_km` are outlets; with no sea, the
// lowest texel is the one outlet. With `seed` 0 each texel drains to its
// steepest neighbour; otherwise to a downhill neighbour drawn with weight
// slope^4 / step length (seeded per texel), so over many steps channels follow the true
// downhill direction, not the grid's eight.
Routing route(const Grid &g, const std::vector<float> &h, const std::vector<float> &rain, double sea_km,
              uint32_t seed = 0);

struct Rates {
    double dt_myr = 1;
    double K = 0.5;          // stream power, per Myr (A in km2, m = 0.5)
    double m = 0.5;
    double G = 1;            // deposition (Yuan et al. 2019), dimensionless
    double D_km2_myr = 20;   // hillslope diffusion
    double sea_km = 0;
    double wave_base_km = 0.1;   // sediment in the sea settles up to this far below its surface
    // Sediment that slides onto a floor this far under the sea is gone: the floor takes it
    // down (history.cpp). By default no floor does.
    double trench_km = 1e9;
    double sea_slope = 0.05;     // and stands no steeper than this under it (continental slopes: ~3 degrees)
};

// One step: uplift, stream power with deposition solved exactly on the tree
// (n = 1), sediment settling in lakes and the sea (what a full stretch of shelf
// can't take goes on past its edge), then hillslope diffusion.
// `sediment` is the loose cover's thickness, km.
void step(const Grid &g, std::vector<float> &h, std::vector<float> &sediment, const std::vector<float> &uplift_km_myr,
          const std::vector<float> &erodibility, const std::vector<float> &rain, const Rates &k, Routing &r);

// One step of a history: lift by `uplift_km_myr`, route the lifted surface
// (seeded as route() is), then step(). Returns the routing it used.
Routing advance(const Grid &g, std::vector<float> &h, std::vector<float> &sediment, const std::vector<float> &uplift_km_myr,
                const std::vector<float> &erodibility, const std::vector<float> &rain, const Rates &k, uint32_t seed);

}   // namespace ecumene::rock
