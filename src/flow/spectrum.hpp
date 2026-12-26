// A giant's colours from its physics (tools/spectra/model.py, which fits the
// constants to Karkoschka's 1994 full-disc spectra and generates
// spectrum_data.inc). Per wavelength, 380-780 nm: a haze mixed through the
// upper gas, absorbing toward the blue unless cold enough to be coated in
// hydrocarbon ices; a thin chromophore at the cloud tops (the "creme brulee"
// model); H2/He Rayleigh scattering, methane absorption and H2 collision-
// induced absorption down to the cloud deck, a Lambert surface whose pressure
// is where the adiabat from the 1 bar temperature reaches the family's
// condensation temperature. Methane's abundance follows the planet's mass.
// Isotropic two-stream layers, combined by adding; then the CIE 1931 observer
// under sunlight, white-balanced to the Sun: what an eye there would see.
#pragma once

#include <array>
#include <string>

namespace ecumene::flow {

// The gas over the clouds: a giant's hydrogen, with methane by its mass, unless
// said otherwise (a rocky world's own air, core/air.hpp).
struct SpectrumAir {
    double hydrogen = 1;    // the share that is a giant's envelope: its methane and its collisions
    double molar_mass = 2.3;
    double rayleigh = 1;    // scattered by a kilogram, over hydrogen's
    double methane = 0;     // mole fraction, besides the envelope's
    double organic = 1;     // how far sunlight can make its brown hazes and stains there: none in oxidising air
    double vapour = 0;      // the share that is steam: where its cloud opens, deep gas that swallows red light
};

struct SpectrumWorld {
    double t1bar = 165;        // K at 1 bar (the giant's temperature key)
    double gravity = 24.79;    // m/s^2
    double radius_km = 71492;
    double haze = 0.2;         // the haze key
    SpectrumAir air = {};
};

// Linear RGB (sRGB primaries), each a plane albedo: a Lambert renderer gives
// back the measured disc (geometric albedo 2/3 of it).
struct SpectrumColours {
    std::array<double, 3> zone{}, belt{}, pole{}, storm{};
    std::array<double, 3> clear{};   // the water family's: its gas with no cloud in it
};

// Whether a cloud family has a physical model: all eight families
// (methane, ammonia, water, clear, alkali, silicate, sulfuric, hydrocarbon).
bool spectrum_family(const std::string &family);

// The family's colours on this world; spectrum_family(family) must hold.
SpectrumColours spectrum_colours(const SpectrumWorld &w, const std::string &family);

// The reflectance (plane albedo) at each of the grid's wavelengths, for tests:
// lambda_nm[i] = 380 + 0.4 i, i < spectrum_samples().
int spectrum_samples();
std::array<double, 3> spectrum_disc_rgb(const SpectrumWorld &w, const std::string &family);

}   // namespace ecumene::flow
