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
void erupt(const PlumeField &f, RockState &state, double from_myr, double to_myr, std::vector<float> *h = nullptr,
           int n = 0, const std::vector<uint8_t> *open = nullptr);

// Pass 1 for a lid world with plumes: its epoch at BASEMENT_N (the swells and
// volcanoes growing, the carves landing), its relief and rock at
// in.history_n. `carved` as run_basement's.
Basement run_lid_basement(const HistoryInput &in, const std::vector<Plume> &p, std::vector<Carved> *carved);

// The lid's elastic thickness, km, from the world's heat now (Earth = 1 at
// its size): Mars's ~100 at Tharsis (McGovern et al. 2004: 70-150), thinner
// on a hot world (Venus ~35), thicker on a cold one.
double elastic_lid_km(double heat, double gravity, double radius_km);

// The cracks the plumes' load opens in the lid, for a lid `life_myr` old
// (dated over it by how far the swells had grown): grabens radial to each
// load on its flanks (out to twice its width), concentric ones beyond, where
// the bent lid's stress turns (Banerdt et al. 1992; Phillips et al. 2001).
void load_fractures(const Grid &g, const std::vector<Plume> &p, double te_km, double gravity, double life_myr,
                    uint32_t seed, std::vector<Fracture> *out);

// A canyon on the greatest plume's flank, where its radial extension opens
// the grabens further and the floor collapses: cut into `h` (several km at
// Mars's swell and rift 1), recorded with its side canyons. None at rift 0 or
// on a swell too low to crack so far.
void open_canyon(const Grid &g, std::vector<float> &h, const std::vector<Plume> &p, double rift, double te_km,
                 uint32_t seed, double life_myr, std::vector<Fracture> *out);

// A shrinking lid's thrust faults (lobate scarps): together they take up the
// strain (contraction_km / radius over any great circle, at a 30 deg dip),
// each throw growing as contraction^0.4 and its length ~300 times its throw
// (Discovery Rupes: ~650 km, ~2 km), many orientations, dated over the lid's
// late life (`life_myr` its age) and placed only on crust older than they are
// (`state` on the history's clock). Watters et al. 2009; Byrne et al. 2014.
void contraction_scarps(const Grid &g, const RockState &state, double contraction_km, double radius_km, double te_km,
                        uint32_t seed, double life_myr, std::vector<Fracture> *out);

// An overturned lid's old crust crumpled into tessera (Venus ~8 %): its
// highest `tessera` share lifted ~1.5 km to stand above the plains the
// overturn floods, its rock kept as old metamorphosed crust (formed twice the
// lid's age ago, `life_myr`), the rest remade as basalt at the overturn (the
// lid's age), and two crossing fold sets recorded for the bake.
void make_tessera(const Grid &g, std::vector<float> &h, RockState &state, double tessera, uint32_t seed,
                  double life_myr, std::vector<Fracture> *out);

}   // namespace ecumene::rock
