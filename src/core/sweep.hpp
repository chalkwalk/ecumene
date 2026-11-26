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
    // If set, each step's maps (equirects, layers apart, no faces) in
    // FRAMES/000, 001, ..., for rendering frames; no midpoints are baked.
    std::string frames;
    // One terrain for every step: the world file's own history, baked once
    // (a rocky world's; BakeOptions::held_history). For sweeping the climate:
    // what changes is what the climate touches now, not 200 Myr of erosion.
    bool hold_history = false;
    BakeOptions bake;
};

struct SweepStep {
    double value = 0;
    std::string note;           // what the derivation chose (family, jets), if anything
    double change = 0;          // large-scale albedo change from the previous step, /255
    double split = -1;          // for a step checked as a seam: the larger half's share of its
                                // change, with the midpoint baked (near 1: a jump; -1: not checked)
    bool seam = false;
};

// The values a sweep visits.
std::vector<double> sweep_values(const SweepOptions &o);

// Bakes each step; `progress` is told of each as it finishes.
std::vector<SweepStep> sweep(Device &device, const World &world, const SweepOptions &o,
                             void (*progress)(const SweepStep &, int index, int steps) = nullptr);

// The steps whose change stands out from the rest: above `factor` times the
// median change and above `floor`/255. A seam to look for.
// Steps flagged as seams by sweep(): a step that changes far more than the
// typical one (factor x the median, and above floor /255) is a candidate; the
// midpoint is baked, and it is a seam if one half still holds more than
// SEAM_SPLIT of the change (a jump stays a jump when looked at closer; a
// steep but smooth change spreads over both halves).
constexpr double SEAM_SPLIT = 0.85;
std::vector<int> sweep_seams(const std::vector<SweepStep> &steps);

}   // namespace ecumene
