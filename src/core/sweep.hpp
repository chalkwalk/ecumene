// Sweeps (docs/unified_space.md): one world baked at a row of values of one
// key, small, to see and to measure how continuous the space of worlds is
// along that key. Previews match full bakes, so a sweep is cheap and fair.
#pragma once

#include <string>
#include <vector>

#include "core/bake.hpp"
#include "core/world.hpp"

namespace ecumene {

struct SweepOptions {
    std::string key;            // a numeric world key, e.g. "giant.temperature"
    double from = 0, to = 1;
    int steps = 8;
    bool log = false;           // geometric spacing (from and to must be > 0)
    int size = 128;             // face size of each bake
    std::string strip;          // if set, a PNG with each step's albedo map, one row each
    BakeOptions bake;
};

struct SweepStep {
    double value = 0;
    std::string note;           // what the derivation chose (family, jets), if anything
    double change = 0;          // large-scale albedo change from the previous step, /255
};

// The values a sweep visits.
std::vector<double> sweep_values(const SweepOptions &o);

// Bakes each step; `progress` is told of each as it finishes.
std::vector<SweepStep> sweep(Device &device, const World &world, const SweepOptions &o,
                             void (*progress)(const SweepStep &, int index, int steps) = nullptr);

// The steps whose change stands out from the rest: above `factor` times the
// median change and above `floor`/255. A seam to look for.
std::vector<int> sweep_seams(const std::vector<SweepStep> &steps, double factor = 3.0, double floor = 1.0);

}   // namespace ecumene
