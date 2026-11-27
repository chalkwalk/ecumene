#pragma once

// A lid world's own processes (lid basements, stage 3b;
// docs/superpowers/specs/2026-11-27-lid-basements-design.md), on the
// history's grid: plumes that grow swells and volcanoes under a lid that
// stays put.

#include <cstdint>
#include <vector>

#include "rock/basement.hpp"
#include "rock/history.hpp"
#include "rock/landscape.hpp"
#include "rock/state.hpp"

namespace ecumene::rock {

// When a lid's processes start on the history's clock: pass 1's start.
constexpr double LID_FROM_MYR = -(BASEMENT_SPAN_MYR + BASEMENT_GAP_MYR);

// A plume under the lid: where, how strong (its share of the world's
// vigour), the swell it raises by the present (km, its height at the centre)
// and how broad (radians, the swell's e-folding), the volcanoes it builds.
struct Plume {
    Vec3 c;
    double vigour = 0, swell_km = 0, width_rad = 0, from_myr = LID_FROM_MYR;
    std::vector<Vent> vents;
};

// The plumes of a world with `plumes` (rock.shields) vigour: more and
// smaller ones on bigger worlds (Mars's ~5: two rises), none at 0. Heights
// go as 1/gravity and the world's size, and stay under what rock holds up.
std::vector<Plume> make_plumes(uint32_t seed, double plumes, double radius_km, double gravity, double from_myr);

// What the plumes raise, as fields on a grid, km by the present: the swells,
// and the volcanoes on them.
struct PlumeField {
    std::vector<float> swell, volcano;
    double from_myr = LID_FROM_MYR;
};
PlumeField plume_field(const Grid &g, const std::vector<Plume> &p);

// The uplift rate, km/Myr, over [t, t + dt) (history's clock): the swells
// grow fast early and slow later, the volcanoes at a steady rate to the
// present; nothing is raised at once.
std::vector<float> plume_uplift(const PlumeField &f, double t_myr, double dt_myr);
std::vector<float> plume_uplift(const Grid &g, const std::vector<Plume> &p, double t_myr, double dt_myr);

// The volcanoes' lava in the rock state: basalt as thick as they grew,
// formed when their last tenth erupted (between from and to, history's clock).
void erupt(const PlumeField &f, RockState &state, double from_myr, double to_myr);

// Pass 1 for a lid world with plumes: its epoch at BASEMENT_N (the swells and
// volcanoes growing, the carves landing), its relief and rock at
// in.history_n. `carved` as run_basement's.
Basement run_lid_basement(const HistoryInput &in, const std::vector<Plume> &p, std::vector<Carved> *carved);

}   // namespace ecumene::rock
