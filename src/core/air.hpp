#pragma once

#include <string>
#include <vector>

#include "core/world.hpp"

// What the air is made of (composition.atmosphere): one row of measured
// properties a gas, read by the greenhouse, the veil, the lapse rate, the
// clouds and the exports, so a new gas is a row, not a branch.
namespace ecumene {

struct Gas {
    const char *name;
    double molar_mass;   // g/mol
    double cp;           // J/kg/K
    // The infrared depth of `bar` of it, over that of Earth's air at 1 bar:
    //   strength * bar^(bar < 1 ? thin : thick), its own lines (and, for the
    //   gases that absorb nothing themselves, the traces an air of it carries);
    //   plus collisions * bar^2 * 9.81/g * cold, what its molecules absorb while colliding.
    double strength, thin, thick;
    double collisions;
    bool collisions_need_cold;   // nitrogen's fade as (T / 90 K)^-2: its band is far-infrared
    double rayleigh;             // light scattered by a kilogram over Earth's air's
    double veil[3];              // a deep column's colour, linear
    int oxidises;                // iron: 2 yes, 1 a little (traces), 0 no
    // Where it freezes and condenses: triple and critical points, and the
    // heat of sublimation over R, K.
    double triple_k, triple_bar, critical_k, critical_bar, sublimation_k;
};

// The gas of that name; Earth's own air for "" (and any name not known).
const Gas &gas_of(const std::string &name);
bool known_gas(const std::string &name);
std::vector<std::string> gas_names();
const Gas &gas_of(const World &world);

// The pressure above which it condenses at a temperature, bar (past the
// critical point, infinite), and the temperature at which `bar` of it does.
double saturation_bar(const Gas &gas, double t_k);
double condenses_k(const Gas &gas, double bar);

// Mean surface temperature, K, under the world's own air (mean_surface_k in
// core/derive.hpp is Earth's mix at any pressure, which a file that names no gas has).
double mean_surface_k(const World &world);
double mean_surface_k(double insolation, double bar, const Gas &gas, double gravity, double steam_bar = 0);

// The clear air's optical depth, and its lapse rate (K/km) under this gravity.
double clear_tau(const World &world);
double lapse_k_per_km(const World &world);

// The size of its weather systems over its radius, Earth's 1: the deformation
// radius, how far a pressure wave runs before the spin turns it (sqrt(R T) / f).
// Held to 0.35-2.5: smaller is finer than a map shows, larger than the world itself.
double eddy_size(const World &world);

// The world as it stands: water a mean surface past ~340-380 K can't keep
// liquid goes up as steam (a runaway greenhouse), adding its pressure and its
// greenhouse to the air. Everything that bakes, derives or exports a world
// starts here; settling twice changes nothing.
World settled(const World &world);
// The share of the air that is steam from the world's own seas.
double steam_share(const World &world);
// The share of its air that is water vapour, whether its seas' or its own ("h2o").
double vapour_share(const World &world);
// How much sunlight (Earth's = 1) its seas stand before they run away to steam:
// 1.3 for a sea world, 1.8 for a nearly dry one (Kodama et al. 2018), and more for
// slow spinners, whose noon clouds shade them (Yang et al. 2014).
double runaway_insolation(const World &world);

// Methane seas (composition.methane). Liquid only between its freezing (90.7 K)
// and boiling, under at least its triple point's pressure. Everything weather
// and rivers do turns on how far a liquid is from freezing and boiling, so the
// climate runs in water's degrees: a temperature times `to_water` (methane at
// 94 K stands where water does at 283). km 0: no such sea on this world.
struct MethaneSea {
    double km = 0, to_water = 1, boils_k = 0;
};
MethaneSea methane_sea(const World &world);

// Ammonia in the water (composition.ammonia, its share by weight): antifreeze.
// It lowers freezing and boiling by nearly as much, so the climate runs in
// water's degrees by a shift alone: a brine `shift_k` colder than water
// behaves as water does. shift_k 0: plain water, or no sea to speak of.
double brine_freezes_k(double ammonia);               // 273.15 for none, 176 at its 1/3 (the eutectic)
double brine_boils_k(double ammonia, double water_boils_k);
double brine_shift_k(const World &world);

// Water that left an airless or nearly airless locked world's day for its night, km over the world.
double night_ice_km(const World &world);

// What in the description can't last: air that would freeze onto the ground,
// rain out, or escape. Said, never corrected.
std::vector<std::string> doubts(const World &world);

}   // namespace ecumene
