// What a world's description implies, before any layer runs (DESIGN.md §5):
// the physical formulas the bakes share, in one place, and `ecumene derive`,
// which prints them. Each is a smooth function of the world's keys, so the
// space of worlds has no seams (docs/unified_space.md).
#pragma once

#include <map>
#include <string>

#include "core/world.hpp"

namespace ecumene {

// Mean surface temperature, K: an airless world's 255 x insolation^(1/4),
// warmed by a greenhouse whose infrared optical depth grows as bar^0.9
// (T^4 scales as 1 + 0.75 tau, the grey two-stream result), calibrated so
// Earth at 1 bar is 288 K. Venus at 92 bar comes out ~745 K, Titan ~97 K,
// Mars ~207 K.
double mean_surface_k(double insolation, double atmosphere_bar);
// A giant's cloud-top temperature, K, from its light and the heat it gives
// off from inside, within 50 to 2000: Jupiter 165, a five-Jupiter world
// 20 million years old ~1300 however far from its star.
double giant_top_k(double insolation, double mass_jupiters, double age_gyr);
double giant_top_k(const World &world);
// The heat a giant gives off from inside, Jupiter's = 1: mass^0.9 up to
// Jupiter (Saturn 0.34, Neptune 0.07; measured, 0.27 to 0.37 and 0.06; Uranus,
// with almost none, is an exception its file sets), mass^1.5
// past it (Burrows et al. 2001's cooling giants), falling as age^-1.25.
double giant_inner_heat(double mass_jupiters, double age_gyr);
// Mean temperature at a latitude (rock_surface.comp's, without the lapse rate).
double surface_k_at(double mean_k, double hadley, double sin_lat);
// The Hadley cell's edge, degrees of latitude: 30 on Earth, nearer the
// equator for a faster spin, out to the poles for a slow one.
double hadley_edge_deg(double rotation_h, double insolation);
// The weight of the water-and-climate layer: grows with water over the first
// 0.2 km, falls as seas boil away from ~340 to ~380 K mean.
// What counts toward that weight: the seas, but no less than a full climate's
// where they are methane, metres of which stay in the air to rain (Titan's).
double weather_km(double sea_km, bool methane);
double climate_weight(double water_km, double mean_k);
// Colder with height, K a km about the mean surface: Earth's 6.5 from
// ~0.3 bar of air, none airless.
double lapse_k_per_km(double atmosphere_bar);
// The share of a hydrogen envelope a world of this radius keeps, 0 to 1
// (~1.5 to ~2.3 Earth radii).
double envelope_share(double radius_km);
// The same for a world: composition.envelope, else by how much larger it is
// than bare rock of its mass, else (no gravity or density given) by its
// radius alone, the band moved out by the light that strips envelopes.
double envelope_share(const World &world);
// body.gravity, else from body.density, else from what a world of its size,
// ice and envelope weighs, m/s^2.
double surface_gravity(const World &world);
// history.life, else by age: how far life covers a world that could bear it.
double life(const World &world);
// Craters: the simple-to-complex diameter, and the depth large basins
// relax toward, km.
double crater_transition_km(double gravity);
double deepest_crater_km(double gravity);

// How much of the surface shows through the air: the air's optical depth
// (tau = bar x (0.1 + haze)), and the share seen, exp(-2 tau) x (1 - envelope).
struct Visibility {
    double tau = 0;
    double envelope = 0;
    double visible = 1;
    double haze_share = 0;   // of tau
};
Visibility surface_visibility(const World &world);

// The escape index: escape speed squared (km^2/s^2) over the airless
// temperature. Moon 0.02, Mercury 0.04, Mars 0.12, Venus 0.36, Earth 0.49.
double escape_q(double g, double r_km, double insolation);
// The crust's iron, FeO weight %: composition.crust_iron, else from where
// the world formed (the light it gets): Mercury ~2, Earth ~8, Mars ~18.
double crust_iron(const World &world);
// Water (km, a global layer) and air (bar) lost since the early epochs:
// history.water_lost and history.air_lost, else from size, gravity, light
// and age. A small world loses both to space; a runaway greenhouse boils
// its water off and keeps its air.
double water_lost_km(const World &world);
double air_lost_bar(const World &world);
// A physical key's value, or its default when the file leaves it out:
// body.age_gyr 4.5, body.tidal_heating 0, composition.water 0,
// composition.atmosphere_bar 0, star.insolation 1, body.gravity 1.62,
// body.radius_km 1737 (the Moon's); other keys 0.
double physical(const World &world, const char *key);
// The knobs a world's physical keys imply (docs/superpowers/plans/
// 2026-11-22-physics-drives-knobs.md, DESIGN.md §5), keyed as rock_params()
// and giant_params() are, without the prefix. The descriptions lay these
// down first and the file's own `rock.*` / `giant.*` keys over them.
std::map<std::string, double> derive_rock_knobs(const World &world);
// Internal heat in Earth's: over the world's life (size, and tides), and
// now (the radiogenic part, falling with age; tides not included).
double heat_past(const World &world);
double heat_now(const World &world);
// history.tectonics, or its default: a hot interior with water to lubricate it.
double tectonics(const World &world);
// The same for the basement's epoch: the heat over the world's life, and the
// water it had then (today's plus what it has lost).
double tectonics_basement(const World &world);
// The tectonic regime of an epoch (three-passes spec, The tectonic regime):
// plates where the plate strength reaches 0.15; else an episodic lid where
// the heat reaches 0.75 of Earth's and the surface 450 K (now only: the
// basement's air is unknown); else a stagnant lid. history.tectonics, when
// set, is both epochs' plate strength.
enum class Regime { Plates, Stagnant, Episodic };
const char *regime_name(Regime r);   // "plates", "stagnant lid", "episodic lid"
Regime regime_basement(const World &world);
Regime regime_now(const World &world);
std::map<std::string, double> derive_giant_knobs(const World &world);
// The main gas's molar mass, g/mol (air's 29 where the file names none, 2.3 on a giant).
double air_molar_mass(const World &world);
// The height over which the air thins by e, km, at a temperature.
double scale_height_km(const World &world, double t_k);
// A rocky world under thick clear air shows a cloud deck, as Venus does, not a
// plain veil: how much, 0 to 1 (0 for Earth's air, for a haze-dominated veil
// such as Titan's, and for a world whose giant keys already make one).
double deck_weight(const World &world);
// The deck's cloud family where the physical keys decide it ("" leaves it to
// the model's choice by temperature): sulfuric over warm CO2 or SO2 air.
std::string derive_giant_family(const World &world);

// Everything above for one world, as text, one quantity a line.
std::string derive_report(const World &world);

}   // namespace ecumene
