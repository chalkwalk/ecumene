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
double band_lat_deg(int b);   // the band's centre, degrees

}   // namespace ecumene::rock
