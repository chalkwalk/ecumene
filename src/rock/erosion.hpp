// Rivers and the valleys they cut, on a world with a sea (Ecumene's own): the
// land drains to the sea along a tree found by a priority flood from the
// shore (lakes fill and spill, so every texel reaches the sea), the rain
// gathers down it, and each texel is cut toward the one it drains to by the
// stream-power law, implicitly (Braun and Willett 2013), so it is stable at
// any step; a little hillslope creep between passes. On the CPU: the tree
// and the sums are serial by nature.
#pragma once

#include <vector>

namespace ecumene::rock {

struct ErosionInput {
    int n = 0;               // texels a face edge
    double radius_km = 0;
    double sea_km = 0;       // sea level; texels below it are the outlets
    double strength = 0;     // rock.erosion times the climate's weight
    double hadley_deg = 30;  // the rain belts' scale (as rock_surface.comp)
};

// Erodes `height` (km, one float a texel) in place. `moisture` is the air's
// moisture, one value a texel (rock_moisture.comp's flood.x). Returns each
// texel's river strength, 0 to 1.
std::vector<float> erode(std::vector<float> &height, const std::vector<float> &moisture, const ErosionInput &in);

}   // namespace ecumene::rock
