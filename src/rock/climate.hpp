// A rocky world's climate: a seasonal energy-balance model by latitude
// (DESIGN.md §6.2; docs/superpowers/specs/2026-11-25-climate-design.md).
// Bands of latitude through the year; sunlight from the tilt, heat carried
// poleward by diffusion, ice that reflects and so cools further. Each band
// holds a land column and a sea column, which trade heat, so continents swing
// through the year more than oceans.
#pragma once

#include <functional>
#include <vector>

namespace ecumene::rock {

constexpr int CLIMATE_BANDS = 90;   // 2° each, south to north
constexpr int CLIMATE_STEPS = 48;   // through the year

// An ice age's push, beyond the ice's own: thinner greenhouse gases, dust and
// lost plants took ~6 W/m2 from Earth at its last one (Köhler et al. 2010), over
// the 2.1 W/m2 a kelvin the model radiates.
constexpr double ICE_AGE_COOLING_K = 6 / 2.1;
constexpr double ICE_AGE_MOST_KM = 0.2;   // water, over the world: past this the rain has frozen too, and no river cuts

// What the air would evaporate from open water at a temperature, Earth's mean
// (288 K) = 1. Penman and Monteith's demand rises with the vapour pressure's
// slope (6 % a K) times the share of the energy that isn't yet going into
// evaporation, 0.75 in the cold to 0.25 in the heat (Scheff and Frierson
// 2014): once nearly all of it is, more heat can't evaporate more.
double evaporative_demand(double t_k);
// The world's rain, Earth's = 1, for a mean dT warmer: held by the water cold
// air can carry (7 %/K), then by the energy to evaporate it (2 %/K at Earth's
// mean, levelling at half as much again: O'Gorman and Schneider 2008).
double total_rain(double dT);

constexpr double SNOWY_SEA = 0.3;   // with less of the world sea than this, too little snow falls to whiten the land

// How free the rain belt is to follow the sun: not at all up to a day twice
// Earth's, wholly past eight (Faulk, Mitchell and Bordoni 2017). What holds it
// is the ground's speed, so a small world counts as turning slower.
double rain_freedom(double rotation_h, double radius_km);

struct ClimateInput {
    double insolation = 1, obliquity_deg = 23.44, rotation_h = 24, atmosphere_bar = 1;
    double gravity = 9.81, mean_k = 288;   // mean_k: mean_surface_k(insolation, bar)
    double hadley_deg = 30, water_km = 3.7, daily_swing_k = 10;
    double year_days = 365.25;
    double slow = 0;                       // 0: the ground's turning holds the rain belt, as Earth's does; 1: it follows the sun to the summer pole (rain_freedom)
    bool from_ice = false;                 // begin frozen: near the edge a world stays as it began
    std::vector<double> land;              // CLIMATE_BANDS land shares, 0..1 (empty: all sea)
};

struct ClimateBands {
    std::vector<float> t_k;                     // CLIMATE_BANDS * CLIMATE_STEPS, band-major: the band's mean
    std::vector<float> t_mean, t_warm, t_cold;  // per band, K
    std::vector<float> ice;                     // per band: the share under ice, 0..1
    std::vector<float> rain, demand, snow_net;  // per band
    std::vector<float> snow_line_km, snow_m;    // per band: how high over the sea a year of snow just outlasts its melt, and what snow falls at most, m of water
    std::vector<double> cloud;                  // per band: cloudiness over the usual (1)
    std::vector<float> sunlight;                // per band: the year's, over the world's mean
    double global_mean_k = 0;
    bool snowball = false;                      // ice over half of every band
};

ClimateBands run_climate(const ClimateInput &in);
// An ice age's climate on the world whose climate now is `today`: ICE_AGE_COOLING_K
// colder, or as much of that as leaves it seas, if it has them now.
ClimateBands ice_age_climate(ClimateInput in, const ClimateBands &today);
double sheet_thickness_km(double half_width_km, double gravity);   // Nye 1951
double land_ice_water_km(const ClimateBands &c, const std::vector<double> &land, double radius_km,
                         double gravity);   // the global water layer locked in land ice
// The land's share of each band: the texels at or over `level`, each in its `band`.
std::vector<double> land_by_band(const std::vector<float> &h, const std::vector<double> &area,
                                 const std::vector<int> &band, double level);
// How much of a world's water its land ice holds. More ice is a lower sea,
// brighter land and more ice again, so it is grown from `start` up (or down) to
// where the climate it leaves wants no more: `at` answers for a trial, `same`
// says when two are near enough. Where that would freeze the sea it stops just
// short: ice over the land stills the weathering that takes carbon dioxide from
// the air, and that holds a world off the edge. Where the sea freezes at its
// fullest it answers `frozen`, with none locked up: a snowball stays one
// whatever its sheets do, and what they hold is the caller's to say.
struct IceWanted {
    double km = 0;         // the ice this climate would keep
    bool frozen = false;   // its sea is frozen over
};
struct GrownIce {
    double locked_km = 0;
    bool frozen = false;
};
GrownIce grow_ice(double water_km, double start_km, const std::function<IceWanted(double locked_km)> &at,
                  const std::function<bool(double, double)> &same);
int climate_band(double sin_lat);   // the band a latitude lies in
double band_lat_deg(int b);   // the band's centre, degrees

// The climate on a map (docs/superpowers/specs/2026-12-26-climate-map-design.md):
// North, Mengel and Short (1983)'s seasonal energy balance on the sphere, the
// ground under a layer of air that mixes and that the prevailing winds carry.
// `land` is each cell's land share on a cube of 6 x n x n; `bands` is
// run_climate's answer for the same world, where it starts.
constexpr int CLIMATE_MAP_N = 32;   // ~300 km on Earth
struct ClimateMap {
    int n = 0;
    std::vector<float> t_k;                            // cells * CLIMATE_STEPS, cell-major: the ground's, at the sea's level
    std::vector<float> t_mean, t_warm, t_cold, ice;    // per cell
    std::vector<float> sea_ice;                        // per cell: the part of the year its sea is frozen, had it any
    std::vector<float> snow_net;                       // per cell: snow a year less its melt, mm, on an ice sheet were there one (it lasts where this is over 0)
    double global_mean_k = 0;
    double ice_edge = 0.5;                             // the sea frozen for more of the year than this covers what the ice does on average
    int years = 0;                                     // run until steady
};
ClimateMap run_climate_map(const ClimateInput &in, const ClimateBands &bands, const std::vector<float> &land, int n,
                           double radius_km);
bool sea_frozen(const ClimateMap &map, const std::vector<float> &land);   // or past stopping: under a third of its sea is open for half the year
// The bands with the map's own snow on their land: a band's one land column
// can't tell a mild coast from Siberia, and keeps ice where summers melt it.
ClimateBands with_map_snow(ClimateBands bands, const ClimateMap &map, const std::vector<float> &land);

// The rain on that map: a steady budget of vapour in each of RAIN_SEASONS
// parts of the year. Winds carry it: the trades in toward the rain belt, the
// westerlies, and what blows in over land hotter than its latitude (the
// monsoon) and out over colder. It rains out where the air rises and where
// the wind climbs. `land` and `height_km` (above the sea; 0 at sea) are on a
// cube of 6 x n x n, n a multiple of the heat's.
constexpr int RAIN_SEASONS = 8;
struct RainMap {
    int n = 0;
    std::vector<float> rain;      // per cell, the year's mean, in ClimateBands' unit (1: 2 m a year)
    std::vector<float> seasons;   // cells * RAIN_SEASONS, cell-major
};
RainMap run_rain_map(const ClimateInput &in, const ClimateBands &bands, const ClimateMap &heat, const std::vector<float> &land,
                     const std::vector<float> &height_km, int n, double radius_km);

}   // namespace ecumene::rock
