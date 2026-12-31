// Rocky worlds (DESIGN.md §5): terrain made in the order the world made it,
// lifted from fluid_advect's tools/rocky_planet.py (6f601ac) onto the GPU.
//
// History runs oldest first, so later events lie on top of earlier ones: the
// crust (and a lowland hemisphere with `dichotomy`), old craters, lava in the
// broad lows at `flood_time`, young craters on the lava, the newest bright
// with rays. Then shields, a rift, valleys, calderas and lineae (not yet
// lifted: see ROADMAP.md).
//
// Changed from rocky_planet.py, on purpose:
// - Craters are drawn in size shells, each with its own random stream, so the
//   craters above any size are the same at every bake size: a preview shows
//   the full bake's basins, only without its smallest craters.
// - The crater count above a radius r follows N(>r) = craters * 1.2 (R/r)^2
//   (r/10 km)^(2 - crater_slope), which is rocky_planet.py's at a smallest
//   crater of 10 km and does not depend on the bake size.
// - Its own random numbers (not numpy's): the same kinds of world, other draws.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "core/bake.hpp"
#include "core/cube.hpp"
#include "core/gpu.hpp"
#include "rock/history.hpp"

namespace ecumene::rock {

struct RockParam {
    const char *key;                // rocky_planet.py's name
    double value;                   // the default
    double low, high;               // the realistic range
    double wild_low, wild_high;
    bool log;                       // drawn on a log scale
    bool integer;                   // a count
    bool lifted;                    // used by Ecumene yet
    const char *effect;
};

const std::vector<RockParam> &rock_params();

// The tilt and the time of year, as the climate kernels take them.
constexpr double EARTH_OBLIQUITY_DEG = 23.44;
struct Seasons {
    double tilt = 1;     // the equator-to-pole contrast over Earth's (negative: warm poles)
    double on = 0;       // 1 when a season is shown, 0 for the year's mean
    double season = 0;   // the northern hemisphere's swing from the mean, in Earth's: +1 its summer at Earth's tilt
    double shift = 0;    // degrees the rain belt has moved north
};
Seasons seasons(double obliquity_deg, double season, double hadley_deg);

// A description: rocky_planet.py's keys (radius_km and gravity included);
// keys not given take their defaults.
struct RockyDescription {
    uint32_t seed = 1;
    std::optional<uint32_t> crater_seed, weather_seed;   // unset: `seed`
    std::map<std::string, double> values;
    bool serial = false;   // tests: one crater a GPU pass, as rocky_planet.py stamps them
    // Tests: craters to carve into the history in place of the record's own
    // big ones (centre, radius km, the history's clock in Myr).
    struct TestCarve {
        Vec3 c;
        double radius_km = 0, clock_myr = 0;
    };
    std::vector<TestCarve> test_carves;
    // A test's own fractures, added to the history's (lid basements).
    std::vector<Fracture> test_fractures;
    // A test's own plates (HistoryInput::plates_given).
    std::function<std::pair<Plates, std::vector<Belt>>(const Grid &)> test_plates;
};

// What a bake did, for logs and tests.
struct RockyStats {
    int craters = 0;          // stamped (after the lowlands' share was skipped)
    int levels = 0;           // GPU passes they needed
    int bright = 0;           // young craters with bright floors or rays
    double smallest_km = 0;   // radius of the smallest crater drawn
    double sea_level_km = 0;  // with water: the sea's level, and the share of the world under it
    double ocean_share = 0;
    double river_max = 0;     // the strongest river (flood.y), 0 to 1; 0 with none
    // The climate model (src/rock/climate.*), with water: its global mean, the
    // share of the world under ice, the water layer locked in land ice, and the
    // shares of the land that are desert (soil) and plants (grass and forest).
    double pool_share = 0, pool_polar = 0;   // under the lakes of a world with too little water for a sea, and how much of them past 50 degrees
    double climate_bands_k = 0;   // the same climate's mean by the latitude bands alone, near climate_mean_k where both are of one world
    double climate_mean_k = 0, ice_share = 0, land_ice_km = 0, desert_share = 0, plant_share = 0;
    // Tropical cyclones: how many, the largest eye's radius, and their latitudes (degrees).
    int cyclones = 0;
    double cyclone_eye_km = 0;
    std::vector<double> cyclone_lat;
    std::vector<Vec3> cyclone_at;        // and where: their centres, and their cloud's radius in radians
    std::vector<double> cyclone_radius;
    // Impacts in time: the craters at least 20 km across that survive (kept by
    // their surface's age, worn under 0.75), those of them on the lowlands and
    // on sea floor younger than 200 Myr, the lowlands' share of the sphere, the
    // surface's age where no history gives one, the smallest crater the air
    // lets through (km across), and the CPU record's size.
    int craters_20km = 0, craters_20km_lowland = 0, craters_20km_young_sea = 0;
    int young_sea_landed = 0;   // craters over 20 km that struck sea floor under 200 Myr, before the water filtered them
    double lowland_share = 0, surface_age_gyr = 0, smallest_air_km = 0;
    int record_size = 0;
    bool history_ran = false;
    double tessera_share = 0;          // old (over 1 Gyr), unflooded ground's share
    double plains_age_spread_gyr = 0;  // the rest's surface ages, 10th to 90th percentile
    int fractures = 0;                 // fractures drawn
    uint64_t fracture_hash = 0;        // the history's fracture record
    int fracture_order_violations = 0; // craters over a fracture drawn on the wrong side of it in age
    int fracture_pairs = 0;            // craters over a fracture
    int vents = 0;                     // volcanoes the history built
    std::vector<uint8_t> flooded;      // where the flood buried the ground whole (tests)   // the terrain history ran (plates, rain, or a lid's own processes)
    int carved_alive = 0;   // craters carved into the history, over 20 km, keeping over a quarter of their relief
    // Wear (Task 4): the mean over the record's craters over 20 km on their own
    // ground, and over those on hard (basement, metamorphic) and soft
    // (sedimentary) rock; the drawn craters older than 2 Gyr, as (x, y, z, radius km).
    double mean_wear = 0, wear_hard = 0, wear_soft = 0;
    std::vector<double> drawn_old;
    double soft_mean = 0;    // the mean target softness of the craters over 20 km drawn after the history
    double lake_share = 0;   // the share of the surface under crater lakes
    double ice_lake_share = 0, ice_lake_cold = 0;   // the share under lakes the ice ages dug, and of those, the part past 40 degrees
    int lakes = 0;           // craters holding one
    int lake_texels = 0;     // texels under them
    double flow_share = 0;   // the share of the surface under lava flows of the last few hundred Myr
    // Sand on the wind (src/rock/sand.*): the shares of the world, and of its open dry
    // ground, under it; its mean depth, m; and the share of it poleward of 60 degrees.
    double glacier_share = 0;   // of the land, in its ice ages
    double sand_share = 0, sand_dry_share = 0, sand_m = 0, sand_polar = 0, sand_tropic = 0;
    double wind_ms = 0, eddy_ms = 0;   // the weather's rms wind, and its eddies' share of it, m/s
    double flow_fresh = 0;   // how fresh the lava on the ground looks, its mean over the surface: 1 new to 0 weathered or none
    double salt_share = 0;   // the share of the surface still showing an old sea's salt
    int later_craters = 0;   // craters drawn that landed since that sea dried
    int later_salted = 0;    // of those, with salt at their centres
    int lake_dry_texels = 0; // of those, in a band where evaporation beats rain (a wide lake's edge only)
};

// The climate model's global mean, K, for this description with Earth's
// share of land spread evenly (a report's: the bake's own coasts move it);
// 0 where the model does not run (dry, or tidally locked).
double model_mean_k(const RockyDescription &d);

// keep_state: fill BakedWorld::state from the history (when it runs).
// held: a history to share (BakeOptions::held_history); empty, it is filled.
BakedWorld bake_rocky(Device &device, const RockyDescription &d, int size, RockyStats *stats = nullptr,
                      bool keep_state = false, History *held = nullptr);

namespace detail {
// scipy's spline_filter along one periodic line, in place (for tests).
void prefilter(double *v, int n, int stride);
// The share of sea round each texel, averaged over `width_rad`:
// a step of rock_moisture.comp's lines, or the breadth of land that turns a current.
constexpr double MOISTURE_STEP_RAD = 0.012, BASIN_LAND_RAD = 0.0349;
std::vector<float> moisture_sea(const std::vector<float> &h, int n, double sea_km, double width_rad);
// The level, km, that holds water_km of water spread over the whole world
// (area: each height's share of the sphere): the sea's, or an old sea's.
double level_holding(const std::vector<float> &h, const std::vector<double> &area, double water_km);
// An old sea of water_km (over the whole world), gathered in one body from the
// lowest ground of `broad` (the height, smoothed) and spilling over the lowest
// pass each time: its depth at each texel of `h`, km (0: dry). Pits apart from
// it stay dry.
std::vector<float> old_sea_depth(const std::vector<float> &h, const std::vector<float> &broad,
                                 const std::vector<double> &area, int n, double water_km);
// Sinks a sea's floor under the lava laid on it (`h`, over what was `bare`), so
// that the sea stands at `sea_km` as it did (`area`: any unit; for tests).
void settle_sea_lava(std::vector<float> &h, const std::vector<float> &bare, const std::vector<double> &area, int n, double R,
                     double sea_km);
// Lava rises through the broad lows of the great basins, up to `volcanism` of
// the world; with `dichotomy`, the lowlands become a plain. `buried`, when
// given: where either covers the ground (0 to 1). (Here for tests.)
void flood(std::vector<float> &h, std::vector<float> &marks, const std::vector<float> &more,
           const std::vector<float> &noise, int n, double volcanism, double dichotomy,
           std::vector<float> *buried = nullptr);
// One crater's lake on a height grid of n a face (km): each texel's lake
// surface, or -1e30 where it holds none (for tests).
std::vector<float> crater_lake(const std::vector<float> &h, int n, double R, const Vec3 &c, double radius_km,
                               double sea_km);
}

}   // namespace ecumene::rock
