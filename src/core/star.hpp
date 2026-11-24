#pragma once

#include <string>

#include "core/world.hpp"

namespace ecumene {

// The effective temperature, K, of a star of spectral type t ("M3", "G2",
// "DA2"); an empty type is the Sun's 5778 K.
double star_temperature_k(const std::string &type, const std::string &world_name);

// Mass and luminosity, in suns, from the spectral type: the main sequence's
// rough laws; brown dwarfs (L, T, Y) and white dwarfs (D) on their own.
double star_mass_suns(const std::string &type);
double star_luminosity_suns(const std::string &type);

// The year, Earth days: body.year_days if set, else Kepler's law from the
// star's mass and the distance its light (star.insolation) puts the world at.
double year_days(const World &world);

}   // namespace ecumene
