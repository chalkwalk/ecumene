// A gas giant from a description (DESIGN.md §4): fluid_advect's
// tools/new_planet.py (6f601ac), lifted to C++. A description is a few dozen
// numbers (size, day, cloud-top temperature, jet speed, band contrast, ...);
// from them and the seed come the winds, the band colours, the storms and the
// weather, as the options of fluid_advect's gasgiant binary, and from those the
// simulation's parameters.
//
// Bakes draw from a native generator (SplitMix64). The derivation can also
// draw from Python's own (Mersenne Twister, seeded and used exactly as Python
// does), and then a description gives the same options as new_planet.py,
// character for character: tests/test_giant checks the logic that way
// against new_planet.py's output for fluid_advect's planets.
//
// Not lifted: --random (drawing a description), rings and moons.
#pragma once

#include "flow/spectrum.hpp"
#include <cstdint>
#include <map>
#include <optional>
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
    bool ring;                  // a ring parameter (src/flow/rings.cpp)
    const char *effect;
};

const std::vector<GiantParam> &giant_params();

// A description: the keys given (as Python reads them: floats), and the cloud
// family if one is named ("methane", "ammonia", ...); otherwise temperature picks it.
struct GiantDescription {
    std::map<std::string, double> values;
    std::string family;
    uint32_t seed = 1;
    std::optional<uint32_t> ring_seed;   // unset: `seed`
    SpectrumAir air = {};   // the gas over its clouds: a giant's, or a rocky world's own
};

// What fluid_advect's PBR lab did to the maps (tools/pbr_maps.py), with the
// settings new_planet.py wrote for it (NAME.lab).
struct GiantLook {
    double bond = 0.34;          // mean albedo, by solid angle
    double contrast_floor = 0.05;   // rms luminance contrast a nearly blank planet is stretched to
    bool veiled = false;         // the deck is under haze: flat normals, no occlusion
    double y_wave = 0;           // strength of a planetary Y of dark absorber (0: none)
    double occlusion = 0.25;     // how much of the cavity term the occlusion map keeps
    double cirrus = 0;           // cirrus threshold, in mean deviations above the latitude (0: none)
    double streaks = 0;          // white methane clouds in threads along the latitudes, 0 to 1 (a cold, stirred giant's)
    uint32_t seed = 0;           // where those lie
};

struct GiantOptions {
    std::string family;          // the cloud family used
    std::string options;         // gasgiant's options, as new_planet.py writes them
    int jets = 0;                // prograde jets a hemisphere
    double deformation = 0;      // radians
    GiantLook look;
};

enum class GiantRandom { Native, Python };

GiantOptions derive_giant(const GiantDescription &d, GiantRandom random = GiantRandom::Native);

// Applies gasgiant options ("--solver --seed 1 --jets ...") to `p`, as
// fluid_advect's main.cpp parses them. Only the options derive_giant writes,
// and the run's own (--res, --particles, ...), are known; others throw.
void apply_options(const std::string &options, SimParams &p);

// How fluid_advect's tools/planet.sh runs a generated planet.
struct GiantRun {
    int warmup = 4000;           // steps
};

}   // namespace ecumene::flow
