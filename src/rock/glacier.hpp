// Ice shaping the ground (docs/superpowers/specs/2026-12-27-glaciers-design.md):
// an ice age's glaciers, routed down the land as rivers are, dig troughs and
// drop what they dug where they melt.
#pragma once

#include <vector>

#include "rock/landscape.hpp"

namespace ecumene::rock {

// An ice age's climate, by climate band (CLIMATE_BANDS): the height over the
// sea where a year's snow just outlasts its melt, what snow can fall on ice, m
// of water a year, and the year's mean at the sea's level, K.
struct IceAge {
    std::vector<double> line_km, snow_m, mean_k;
    double lapse_k_km = 6.5;
    bool any() const { return !line_km.empty(); }
};

struct Glaciers {
    std::vector<float> dug_km;     // how far the ice lowered each texel
    std::vector<float> laid_km;    // what it dropped there
    std::vector<float> flux_km3;   // the ice through each texel, km3 a year at its fullest
    double dug_km3 = 0, laid_km3 = 0, to_sea_km3 = 0;
    double ice_km3 = 0;            // how much of it stood at its fullest
    double ice_share = 0;          // the share of the land under it
};

// A glacier's width and thickness, km, by the ice it carries, km3 a year.
double glacier_width_km(double flux_km3);
double glacier_thick_km(double flux_km3);

// Lowers and raises `h` (and `sediment`, the loose cover) as the ice ages do.
// `sea_km`: the ice age's sea; -1e9 with none, and then no snow, nor glaciers. `soft`: how easily each texel's
// rock wears, about 1 (empty: all alike). `most_km3`: the world's water; where its ice would be more, less land has any.
Glaciers glaciate(const Grid &g, std::vector<float> &h, std::vector<float> &sediment, const IceAge &age, double sea_km,
                  const std::vector<float> &soft = {}, double most_km3 = 1e30);

}   // namespace ecumene::rock
