// The late history of a rocky world, after the craters (rocky_planet.py's
// shields, rift, valleys, calderas and lineae), on the CPU: a few hundred
// small stamps each, many following paths that read the height as they go,
// so serial by nature. They run on the fields read back from the GPU, at the
// bake's size, and go back up for the surface kernel.
#pragma once

#include <functional>
#include <vector>

#include "core/cube.hpp"

namespace ecumene::rock {

// A world's fields, one texel after another (faces of n x n, rows from the
// top): height in km; marks (mare, fresh, dark, pit) and more (plume,
// lines, low, wobble), four floats a texel, as the GPU buffers hold them.
struct Fields {
    int n = 0;
    std::vector<float> height, marks, more;
};

struct Top {   // a shield volcano's summit and radius (radians), for its cloud plume
    Vec3 c;
    double a;
};

// Random numbers for one purpose (src/rock/rocky.cpp's streams).
struct StampRandom {
    std::function<double()> uniform;   // [0, 1)
    std::function<double()> normal;    // standard normal
};

// Each returns at once when its key is 0.
std::vector<Top> shields(Fields &f, int count, StampRandom &rng, double *lon_deg);
void rift(Fields &f, double strength, const double *shield_lon_deg, StampRandom &rng);
void valleys(Fields &f, double strength, StampRandom &rng);
void calderas(Fields &f, int count, StampRandom &rng);
void lineae(Fields &f, int count, StampRandom &rng);

}   // namespace ecumene::rock
