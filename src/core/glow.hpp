// How brightly something hot glows, in the emission map's unit: the radiance
// of a white (albedo 1) surface lit face-on by the Sun at Earth's distance,
// band by band. Planck's law at three wavelengths (610, 550 and 465 nm, for
// R, G and B) over the Sun's spectral irradiance there. Rock at 1500 K glows
// about 0.4 in red and 0.01 in blue; a 2000 K giant about 20 in red.
// shaders/glow.glsl is the same for the GPU.
#pragma once

#include <array>
#include <cmath>

namespace ecumene {

inline std::array<double, 3> blackbody_glow(double kelvin)
{
    if (kelvin < 300)
        return {0, 0, 0};
    const double lambda_nm[3] = {610, 550, 465};
    const double sun[3] = {1.70, 1.85, 2.00};   // W m^-2 nm^-1 at 1 AU, about
    const double pi = 3.14159265358979;
    std::array<double, 3> out{};
    for (int c = 0; c < 3; c++) {
        double l = lambda_nm[c] * 1e-9;
        double x = 1.438777e-2 / (l * kelvin);
        double b = 1.191043e-16 / std::pow(l, 5) / std::expm1(x) * 1e-9;   // W m^-2 sr^-1 nm^-1
        out[std::size_t(c)] = b / (sun[c] / pi);
    }
    return out;
}

}   // namespace ecumene
