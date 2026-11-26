#pragma once

// Pass 1 for a plate world: an older epoch of its own plates, run before the
// history (docs/superpowers/specs/2026-11-23-three-passes-design.md, Pass 1).
// Today's continents, met by older boundaries: their belts rise and wear
// down, sutures metamorphose, and what is left shows where pass 2 never
// reached (interiors, shields).

#include <vector>

#include "rock/history.hpp"

namespace ecumene::rock {

constexpr int BASEMENT_N = 128;                 // pass 1's grid (never finer than the history's)
constexpr double BASEMENT_SPAN_MYR = 400;       // the epoch: belts in its first BASEMENT_BELTS_MYR, then wearing
constexpr double BASEMENT_BELTS_MYR = 250;
constexpr double BASEMENT_GAP_MYR = 300;        // quiet time between the epoch's end and pass 2's start
constexpr int BASEMENT_STEPS = 120;
constexpr uint32_t BASEMENT_SEED = 0x6F6C6431u;  // "old1": the older plates' stream
constexpr double BASEMENT_TROUGH_KM = 1;          // old rifts fill with sediment to within this of their surroundings (aulacogens)

struct Basement {
    std::vector<float> relief_km;   // at history_n: what pass 1 left on the continents, mean 0 over them; 0 at sea
    RockState state;                // at history_n, on the history's clock (formed_myr < 0: before it)
};

// `land`: pass 2's continental field at in.history_n.
// `carved`: the carves landing in its epoch (HistoryInput::carves), as they land.
Basement run_basement(const HistoryInput &in, const std::vector<float> &land, std::vector<Carved> *carved = nullptr);

}   // namespace ecumene::rock
