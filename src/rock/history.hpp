#pragma once

// A world's history: plates raise belts, rivers cut and fill, slopes wear
// back, over 200 Myr on a fixed grid (256 a face), then carried to the
// output size, where the same laws run a little longer at each doubling.

#include <cstdint>
#include <functional>
#include <vector>

#include "rock/glacier.hpp"
#include "rock/landscape.hpp"
#include "rock/state.hpp"

namespace ecumene::rock {

// Rock strength (erodibility), at every scale down to the texel: exp(contrast * fbm).
// The same lattice at any n, so each size samples one field.
std::vector<float> erodibility(int n, uint32_t seed, double contrast);

// Rain, relative: strength times the climate's belts by latitude, or, on a world
// that keeps one face to its star, times what its own air lets fall (LockedAir::rain, any size; empty: it turns).
std::vector<float> rain_field(const Grid &g, double strength, double hadley_deg, const std::vector<float> &noon_rain);

// The broad height the crust floats at: h smoothed over about 600 km (on
// Earth's radius scale), with no kinks along any grid's lines. `n` is h's size.
std::vector<float> broad_height(const Grid &g, const std::vector<float> &h, int n);

// The belts' uplift at time t (uplift_km_myr), as crust bends: smoothed over
// about 100 km, so it does not jump where a texel's nearest boundary changes.
// An ocean arc's envelope is bent too, then broken into its volcanoes.
struct Plates;
struct Belt;
// `arc_out`, when given, receives the arc's part of the result (its envelope
// times `volcanic`).
std::vector<float> tectonic_uplift(const Plates &p, const std::vector<Belt> &b, const Grid &g, double t_myr,
                                   std::vector<float> *arc_out = nullptr);

// Pass 2's span: the history's clock runs from 0 to this, the present.
constexpr double HISTORY_SPAN_MYR = 200;

// A crater carved into the history: its centre, radius and fresh depth, and
// when it lands on the history's clock (pass 2 runs 0 to 200 Myr; the
// basement's epoch and everything before it are negative). `id`: the
// crater's own (rocky.cpp's Crater::id), the same whatever else the record holds.
struct Carve {
    Vec3 c;
    double radius_km = 0, depth_km = 0, clock_myr = 0;
    uint64_t id = 0;
};

// A carve at the history's end: its relief then (rim's mean height over its
// floor's), against its fresh depth.
struct Carved {
    uint64_t id = 0;
    double fresh_depth_km = 0, end_relief_km = 0;
};

// A volcano's summit (a lid world's plume vents): where it stands, how wide
// (radians of the sphere) and how tall it grows, km.
struct Vent {
    Vec3 c;
    double radius_rad = 0, peak_km = 0;
    double activity = 1;   // its share of the recent flows, against the others'
};

// A crack or fold the history made, for the bake to draw at its size (lid
// basements): a path of points on the sphere, its width and throw, km, and
// when it formed, Myr before the present.
struct Fracture {
    enum class Kind : uint8_t { Graben, Thrust, Fold };
    Kind kind = Kind::Graben;
    std::vector<Vec3> path;
    double width_km = 0, throw_km = 0, age_myr = 0;
};

// The water locked in ice on land, as a layer over the world, km: now, and in
// the depth of an ice age.
struct LandIce {
    double now_km = 0, cold_km = 0;
    IceAge age;   // that depth's climate, for its glaciers; empty: none
};

struct HistoryInput {
    uint32_t seed = 1;
    double radius_km = 6371;
    double gravity = 9.81;               // m/s2: how high rock can stand
    double water_km = 0;                 // the sea, spread over the world; 0: none
    double continents = 0;               // 0: no plates
    double rain_strength = 0;            // rock.erosion times the climate's weight
    double hadley_deg = 30;
    double erodibility_contrast = 0.5;
    double ice = 0;                      // the crust's ice (rock.ice): 0.5 and over, an icy crust
    std::vector<float> noon_rain;        // a tidally locked world's rain (LockedAir::rain); empty: it turns
    bool basement = false;               // pass 1: an older epoch of plates first (a plate regime then)
    std::vector<float> crust_256;        // the crust at history_n, km
    std::vector<Carve> carves;           // the big craters, by the clock they land at
    double crust_formed_myr = -100;      // a lid world's crust (no plates): when it formed, on the history's
                                         // clock (HISTORY_SPAN_MYR minus its surface age)
    // A lid world's own processes (lid basements, stage 3b).
    bool lid = false;                    // no plates now
    double plumes = 0;                   // rock.shields: the plumes' vigour, 0 none
    double rift = 0;                     // rock.rift: how far a cracked flank opens into a canyon
    double contraction_km = 0;           // radius lost as the lid cooled
    double tessera = 0;                  // an overturned lid's old crust left standing, share
    double basement_continents = 0;      // the plate strength in pass 1, on a world with plates then and a lid now
    double old_granite = 1;   // how much of those old continents is light crust, which still floats: made only with water (Campbell & Taylor 1983)
    double heat = 0.5;                   // the world's heat now (Earth = 1): the lid's thickness
    // The climate's land ice, from the land's share of each band (climate.hpp): what it
    // locks up lowers the sea. Unset: no ice.
    std::function<LandIce(const std::vector<double> &land)> land_ice;
    // Tests: the last 200 Myr's plates and their boundaries' windows (the history's
    // clock), in place of the seed's.
    std::function<std::pair<Plates, std::vector<Belt>>(const Grid &)> plates_given;
    int out_n = 256;
    int history_n = 256;
};

struct History {
    std::vector<float> height;     // km, at out_n
    std::vector<float> sediment;   // km of loose cover
    std::vector<float> river;      // 0 to 1
    double ice_share = 0;          // of the land, under the ice ages' glaciers
    std::vector<float> ice_dug_km; // how far the ice ages' glaciers lowered each texel (empty: no ice)
    double sea_km = -1e9;          // the level holding the water; -1e9 with none
    RockState state;               // at out_n; its formed_myr is each kind's age before the present, Myr
    // Which world a held copy stands in for (rock::bake_rocky's `held`): the
    // input's scalars but the climate's rain, which a held sweep freezes on
    // purpose. 0: not made yet.
    uint64_t key = 0;
    std::vector<Carved> carved;    // each carve's state at the end
    std::vector<float> lowered_km; // the bedrock worn away over pass 2 (its 200 Myr), km, at out_n
    std::vector<float> buried_km;  // what was laid down over it in that time, km, at out_n
    std::vector<Vent> vents;           // a lid world's volcanoes
    std::vector<Fracture> fractures;   // a lid world's cracks, scarps and folds
};

History run_history(const HistoryInput &in);

// River strength, 0 to 1, where enough rain gathers on land.
// `seed` as route()'s: 0 for steepest descent.
std::vector<float> rivers(const Grid &g, const std::vector<float> &h, const std::vector<float> &rain, double sea_km,
                          uint32_t seed = 0);

}   // namespace ecumene::rock
