// A gas giant from a description (DESIGN.md §4): fluid_advect's
// tools/new_planet.py (6f601ac), lifted to C++. A description is a few dozen
// numbers (size, day, cloud-top temperature, jet speed, band contrast, ...);
// from them and the seed come the winds, the band colours, the storms and the
// weather, as the options of fluid_advect's gasgiant binary, and from those the
// simulation's parameters.
//
// The derivation draws from Python's own random generator (Mersenne Twister,
// seeded and used exactly as Python does), so a description gives the same
// options here as in new_planet.py, character for character; tests/test_giant
// checks that against new_planet.py's output for fluid_advect's planets.
//
// Not lifted: --random (drawing a description), rings and moons, and the PBR
// lab's options (Bond albedo, cirrus, the Y wave); they come with their layers.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "flow/sim.hpp"

namespace ecumene::flow {

struct GiantParam {
    const char *key;            // new_planet.py's name
    double value;               // the default
    bool integer_default;       // Python holds the default as an int (it prints without ".0")
    double low, high;           // the realistic range
    double wild_low, wild_high;
    bool integer;               // a count
    bool ring;                  // a ring parameter (accepted, not yet used)
    const char *effect;
};

const std::vector<GiantParam> &giant_params();

// A description: the keys given (as Python reads them: floats), and the cloud
// family if one is named ("methane", "ammonia", ...); otherwise temperature picks it.
struct GiantDescription {
    std::map<std::string, double> values;
    std::string family;
    uint32_t seed = 1;
};

struct GiantOptions {
    std::string family;          // the cloud family used
    std::string options;         // gasgiant's options, as new_planet.py writes them
    int jets = 0;                // prograde jets a hemisphere
    double deformation = 0;      // radians
};

GiantOptions derive_giant(const GiantDescription &d);

// Applies gasgiant options ("--solver --seed 1 --jets ...") to `p`, as
// fluid_advect's main.cpp parses them. Only the options derive_giant writes,
// and the run's own (--res, --particles, ...), are known; others throw.
void apply_options(const std::string &options, SimParams &p);

// How fluid_advect's tools/planet.sh runs a generated planet.
struct GiantRun {
    int warmup = 4000;           // steps
};

}   // namespace ecumene::flow
