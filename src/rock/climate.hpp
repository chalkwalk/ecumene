// A rocky world's climate: a seasonal energy-balance model by latitude
// (DESIGN.md §6.2; docs/superpowers/specs/2026-11-25-climate-design.md).
// Bands of latitude through the year; sunlight from the tilt, heat carried
// poleward by diffusion, ice that reflects and so cools further. Each band
// holds a land column and a sea column, which trade heat, so continents swing
// through the year more than oceans.
#pragma once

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

struct ClimateInput {
    double insolation = 1, obliquity_deg = 23.44, rotation_h = 24, atmosphere_bar = 1;
    double gravity = 9.81, mean_k = 288;   // mean_k: mean_surface_k(insolation, bar)
    double hadley_deg = 30, water_km = 3.7, daily_swing_k = 10;
    double year_days = 365.25;
    std::vector<double> land;              // CLIMATE_BANDS land shares, 0..1 (empty: all sea)
};

struct ClimateBands {
    std::vector<float> t_k;                     // CLIMATE_BANDS * CLIMATE_STEPS, band-major: the band's mean
    std::vector<float> t_mean, t_warm, t_cold;  // per band, K
    std::vector<float> ice;                     // per band: the year-mean ice share, 0..1
    std::vector<float> rain, demand, snow_net;  // per band
    double global_mean_k = 0;
    bool snowball = false;                      // ice over half of every band
};

ClimateBands run_climate(const ClimateInput &in);
double sheet_thickness_km(double half_width_km, double gravity);   // Nye 1951
double land_ice_water_km(const ClimateBands &c, const std::vector<double> &land, double radius_km,
                         double gravity);   // the global water layer locked in land ice
// The land's share of each band: the texels at or over `level`, each in its `band`.
std::vector<double> land_by_band(const std::vector<float> &h, const std::vector<double> &area,
                                 const std::vector<int> &band, double level);
int climate_band(double sin_lat);   // the band a latitude lies in
double band_lat_deg(int b);   // the band's centre, degrees

}   // namespace ecumene::rock
