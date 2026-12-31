#include "core/derive.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/air.hpp"
#include "core/bake.hpp"
#include "core/conditions.hpp"
#include "core/glow.hpp"
#include "flow/giant.hpp"
#include "flow/rings.hpp"
#include "rock/impacts.hpp"
#include "rock/rocky.hpp"

namespace ecumene {

namespace {

constexpr double AIRLESS_K = 255;           // at Earth's insolation, with Earth's albedo
constexpr double EARTH_MEAN_K = 288;        // Earth's mean, at 1 bar
constexpr double GREENHOUSE_EXPONENT = 0.9; // infrared depth as bar^0.9 (pressure broadening, less than linear)
// A giant's cloud tops (about 1 bar) stand at 1.324 times the temperature it
// radiates at (Jupiter: 165 K over 124.4 K, Li et al. 2012), which balances
// the light it absorbs (251 K at Earth's distance, albedo 0.34) and the heat
// from inside (Jupiter's 5.4 W/m^2, ~99 K).
constexpr double GIANT_TOP_OVER_EFFECTIVE = 1.324, GIANT_LIT_K = 251, JUPITER_INNER_K = 99;
constexpr double JUPITER_G = 24.79, JUPITER_KM = 71492;
constexpr double CLIMATE_WATER_KM = 0.2;       // water over which the climate layer grows in
constexpr double BOIL_FROM_K = 340, BOIL_SPAN_K = 40;
constexpr double ENVELOPE_FROM_KM = 9500;      // ~1.5 Earth radii
constexpr double ENVELOPE_SPAN_KM = 5000;      // to ~2.3
// With its mass known, a world's envelope shows as size its rock can't explain:
// against a bare rock-iron world of its mass (R = M^0.27, Zeng et al. 2016). A
// deep ocean swells one by up to ~20 %; hydrogen by far more. Past ~3.5 Earth
// radii no mix of rock and water reaches. Under ~1.3 no hydrogen lasts.
constexpr double PUFF_FROM = 1.15, PUFF_SPAN = 0.35, MASS_RADIUS_EXP = 0.27;
constexpr double ALL_GAS_FROM_KM = 16000, ALL_GAS_SPAN_KM = 6000, TOO_SMALL_KM = 8200, TOO_SMALL_SPAN_KM = 1300;
// The radius valley moves out with the light that strips envelopes (about
// S^0.1: Van Eylen et al. 2018).
constexpr double VALLEY_LIGHT_EXP = 0.1;
constexpr double EARTH_G = 9.81, G_PER_RHO_KM = 2.796e-4;   // m/s^2 per g/cm^3 per km of radius
constexpr double DEEPEST_CRATER_KM = 12;       // at the Moon's gravity; scales as g^0.7
constexpr double MOON_G = 1.62;
// Life covering the land takes time: the first billion years are bare.
// (Earth's took four; a world picked for its green is given it by two.)
constexpr double LIFE_FROM_GYR = 0.5, LIFE_SPAN_GYR = 1.5;
constexpr double LAPSE_K_KM = 6.5;            // Earth's mean lapse rate
constexpr double LAPSE_FULL_BAR = 0.3;        // air from which it holds in full (thin air: radiative, little)

double smooth01(double x)
{
    x = std::clamp(x, 0.0, 1.0);
    return x * x * (3 - 2 * x);
}

double number(const World &w, const char *key, double fallback)
{
    auto it = w.numbers.find(key);
    return it == w.numbers.end() ? fallback : it->second;
}


// Ice line: the crust is icy where the airless world is colder than this.
constexpr double ICE_LINE_K = 190, ICE_LINE_SPAN_K = 50;   // Callisto 0.6, Ceres ~0.5, Mars 0
constexpr double ICE_MAX = 0.6;
constexpr double ICE_LOST_TIDAL = 0.6;                      // tidal heating that drives it all out (Io)

// Heat (Earth = 1). Radiogenic heat flux scales with radius (volume over
// area); it halves about every 2 Gyr; tides add on top (Io's 30x Earth's
// flux reads as fully resurfaced at 1).
constexpr double EARTH_RADIUS_KM = 6371, HEAT_AGE_GYR = 4.5, HEAT_FALL_GYR = 3, TIDAL_HEAT = 3;
// Tectonics: a hot interior (Earth's) with water (0.1 km lubricates).
constexpr double PLATES_FROM = 0.6, PLATES_SPAN = 0.4, PLATES_WATER_KM = 0.1;
// Volcanism over the world's life: from a body a tenth of Earth's heat.
constexpr double ERUPT_FROM = 0.1, ERUPT_SPAN = 0.6;
constexpr double LAVA_MAX = 0.6;                     // the lava share at full volcanism (Venus)
constexpr double LAVA_ICE = 0.4;                     // ice in the crust that stops silicate lava (Callisto)
// Craters: a world remade by its heat now (Venus, Io) has a young surface:
// Venus's last overturn ~0.5 Gyr ago (McKinnon et al. 1997: 0.3-0.8 Gyr), and
// tides younger (Europa ~0.06 Gyr, Zahnle et al. 2003; Io's none).
constexpr double RESURFACE_FROM = 0.5, RESURFACE_SPAN = 0.5;
constexpr double LID_OVERTURN_GYR = 0.5, TIDES_YOUNGER = 0.1;
constexpr double DEGRADE_MOON = 0.6;                 // at 4.5 Gyr, airless rock (the old default)
// Rays fade in ~1.1 Gyr on the Moon (Hawke et al. 2004: Copernican craters): 0.24 of 4.5 Gyr.
constexpr double RAYS_MOON = 0.24, RAYS_AIR_BAR = 0.001;
// The share of the crater record landed before the flood: the Moon's maria
// ~3.7 Gyr old (0.85 of its record before), late floods on a world still hot.
constexpr double FLOOD_EARLY = 0.85, FLOOD_SPAN = 0.1;
constexpr int SHIELDS_MAX = 6;
constexpr double MARE_DARK_MOON = 0.55, MARE_FEO_MOON = 8;   // crust_iron at the Moon's place
constexpr double PLAINS_LEAST = 0.38;   // plains with hardly any iron still stand out by their make: Mercury's by ~15 % (Denevi et al. 2009)
constexpr double PLATES_REGIME = 0.15;   // plate strength from which an epoch is a plate regime
constexpr double EPISODIC_HEAT = 0.75, EPISODIC_K = 450;   // hot inside and stiff, dry and hot at the top (Venus)
constexpr double SHIELDS_LID = PLATES_REGIME;   // plates past this and no lid stands still enough (shields, their rift)
constexpr double SHIELD_FROM = 0.3, SHIELD_SPAN = 0.3, RIFT_FROM = 0.4, RIFT_SPAN = 0.2;   // Mars ~5 (its file's), Mercury ~1 (no rise); Mars cracks (0.53), Mercury (0.38) doesn't
constexpr double MOON_GRAVITY = 1.62, ROUGH_GRAVITY_EXP = 0.2, ICE_SMOOTHS = 0.6;
// Contraction: a lid world shrinks as it cools, most where its iron core is big
// (the core's share from the bulk density over rock's ~3.3 g/cc): Mercury's
// radius by ~5-7 km (Byrne et al. 2014), Mars's ~1-3 (Nahm & Schultz 2011),
// the Moon's under ~1 (Watters et al. 2010). Plates and an overturning lid
// release the strain instead.
constexpr double CONTRACTION_PER_KM = 2.74e-3, CONTRACTION_ROCK_GCC = 3.3, CONTRACTION_CORE_SPAN = 2.4,
                 CONTRACTION_MANTLE = 0.05, CONTRACTION_GYR = 1.5;
// Tessera: the old, crumpled crust an overturn leaves standing (Venus ~7-8 %,
// Ivanov & Head 2011).
constexpr double TESSERA_EPISODIC = 0.08;
// Air and water. Dust: thin air (from ~3 mbar) lifts it on a dry world;
// thick air (Venus) and seas hold it down.
constexpr double DUST_MAX = 0.9, DUST_AIR_BAR = 0.003, DUST_WET_KM = 0.3, DUST_THICK_BAR = 1, DUST_THICK_SPAN = 2;
constexpr double WEATHERED_GYR = 0.5;   // rock ground to dust, rusted and leached of its salts, by this e-fold of the world's age
constexpr double ROCK_ALBEDO = 0.12, ICE_ALBEDO = 0.1, DUST_ALBEDO = 0.12, COLD_ICE_ALBEDO = 0.25, COLD_ICE_K = 105,
                 SHELL_ALBEDO = 0.55, SULFUR_ALBEDO = 0.43;   // sulfur and its frost: Io's plains, ~0.55
// Caps: frost at the poles of a dry world with some air (Mars's CO2 and water).
constexpr double AIR_FROST_BAR = 1e-6;   // an air this thin still moves its own frost about (Pluto's, Triton's)
constexpr double FROST_K = 200, FROST_SPAN_K = 40, CAPS_AIR_BAR = 0.001, CAPS_DRY_KM = 0.2;
constexpr double CLOUDS_MAX = 0.6, CLOUDS_WET_KM = 0.5, CLOUDS_AIR_BAR = 0.3;
constexpr double STORMS_MAX = 2, STORMS_THICK_BAR = 0.5;
constexpr double DRIED_BY_GYR = 1;   // a world that dries does by about then (Mars's seas and lakes: gone ~3.5 Gyr ago)
constexpr double VALLEYS_MAX = 0.6, VALLEYS_WARM_K = 150, VALLEYS_SPAN_K = 50, VALLEYS_HOT_K = 400, VALLEYS_HOT_SPAN = 100;
constexpr double EROSION_WET_KM = 0.2, EROSION_AIR_BAR = 0.3;

// Conditioned processes (step 4): what was one hand-written world each.
// Tides: a dry crust erupts sulfur (Io) through calderas.
constexpr double SULFUR_TIDES = 0.3, SULFUR_SPAN = 0.4, SULFUR_ICE = 0.2;
constexpr double PATERAE_IO = 425, IO_KM = 1822, PATERAE_SPAN = 0.5, SULFUR_HIDES_LAVA = 0.8;
// An ice shell flexed by tides over an ocean cracks (Europa 400, Enceladus ~140).
constexpr double SHELL_ICE = 0.1, SHELL_ICE_SPAN = 0.2, SHELL_TIDES = 0.15, SHELL_MELTS_K = 170, SHELL_MELT_SPAN = 30;
constexpr double LINEAE_EUROPA = 400, EUROPA_KM = 1561, CHAOS_MAX = 0.5, CHAOS_TIDES = 0.4;
// The cold: nitrogen ice convecting in the deepest basin; tholins where a
// methane-bearing air's haze falls out (Pluto).
constexpr double NITROGEN_MAX = 0.05, NITROGEN_K = 60, NITROGEN_SPAN = 15, NITROGEN_KM = 800;
constexpr double THOLINS_MAX = 0.8, THOLINS_K = 80, THOLINS_SPAN = 30, THOLINS_BAR = 2e-6;

// How far the air oxidises (rusts) iron-bearing dust: 1 oxidising, 0 reducing.
double oxidising(const World &world) { return gas_of(world).oxidises / 2.0; }

}   // namespace

double surface_k_at(double mean_k, double hadley, double sin_lat)
{
    double contrast = 40 * std::clamp(std::sqrt(30 / hadley), 0.5, 1.6);
    return mean_k * (1 + contrast / 288 * (1.0 / 3 - sin_lat * sin_lat));
}

double heat_past(const World &world)
{
    return physical(world, "body.radius_km") / EARTH_RADIUS_KM + TIDAL_HEAT * physical(world, "body.tidal_heating");
}

double heat_now(const World &world)
{
    return physical(world, "body.radius_km") / EARTH_RADIUS_KM *
           std::exp((HEAT_AGE_GYR - physical(world, "body.age_gyr")) / HEAT_FALL_GYR);
}

double tectonics(const World &world)
{
    if (world.numbers.count("history.tectonics"))
        return physical(world, "history.tectonics");
    return smooth01((heat_now(world) - PLATES_FROM) / PLATES_SPAN) *
           smooth01(physical(world, "composition.water") / PLATES_WATER_KM);
}

double tectonics_basement(const World &world)
{
    if (world.numbers.count("history.tectonics"))
        return physical(world, "history.tectonics");
    return smooth01((heat_past(world) - PLATES_FROM) / PLATES_SPAN) *
           smooth01((physical(world, "composition.water") + water_lost_km(world)) / PLATES_WATER_KM);
}

const char *regime_name(Regime r)
{
    switch (r) {
    case Regime::Plates: return "plates";
    case Regime::Episodic: return "episodic lid";
    default: return "stagnant lid";
    }
}

Regime regime_basement(const World &world)
{
    if (tectonics_basement(world) >= PLATES_REGIME)
        return Regime::Plates;
    return heat_past(world) >= EPISODIC_HEAT ? Regime::Episodic : Regime::Stagnant;
}

Regime regime_now(const World &world)
{
    if (tectonics(world) >= PLATES_REGIME)
        return Regime::Plates;
    const double k = mean_surface_k(world);
    return heat_now(world) >= EPISODIC_HEAT && k >= EPISODIC_K ? Regime::Episodic : Regime::Stagnant;
}

double physical(const World &world, const char *key)
{
    static const std::map<std::string, double> defaults = {
        {"body.age_gyr", 4.5},          {"body.tidal_heating", 0},        {"composition.water", 0},
        {"composition.atmosphere_bar", 0}, {"star.insolation", 1},        {"body.radius_km", 1737}};
    if (std::string(key) == "body.gravity")
        return surface_gravity(world);
    auto d = defaults.find(key);
    return number(world, key, d == defaults.end() ? 0.0 : d->second);
}

// Whether a world's stated weight leaves room for ice, 1 to 0: Europa's 3.0
// g/cc unsqueezed does, Io's 3.5 is rock and iron. Its own gravity squeezes
// it, Earth by about a third (5.5 from 4.05), Mars by 7 %.
double ice_by_weight(const World &world)
{
    if (!world.numbers.count("body.gravity") && !world.numbers.count("body.density"))
        return 1;
    const double g = surface_gravity(world), r = physical(world, "body.radius_km");
    const double rho = 3 * g / (4 * M_PI * 6.674e-11 * r * 1e3) / 1000;
    return 1 - smooth01((rho / (1 + 0.36 * g * r / (9.81 * 6371)) - 3.0) / 0.4);
}

std::map<std::string, double> derive_rock_knobs(const World &world)
{
    std::map<std::string, double> k;
    const double t0 = mean_surface_k(physical(world, "star.insolation"), 0);
    const double tidal = physical(world, "body.tidal_heating");
    k["ice"] = world.numbers.count("composition.ice")
                   ? physical(world, "composition.ice")
                   : ICE_MAX * smooth01((ICE_LINE_K - t0) / ICE_LINE_SPAN_K) * (1 - smooth01(tidal / ICE_LOST_TIDAL)) *
                         ice_by_weight(world);

    const double age = std::max(physical(world, "body.age_gyr"), 0.01);
    // What flows here: methane, where it can, does all that water does to the ground.
    const MethaneSea methane = methane_sea(world);
    const double bar = physical(world, "composition.atmosphere_bar"),
                 water = methane.km > 0 ? methane.km : physical(world, "composition.water");
    // A world file's own continents are its plates: the rest follows from them.
    const double ice = k["ice"], now = heat_now(world),
                 plates = world.numbers.count("rock.continents")
                              ? std::clamp(physical(world, "rock.continents"), 0.0, 1.0)   // past 1: more land, not more plates
                              : tectonics(world);
    const double erupted = world.numbers.count("history.volcanism")
                               ? physical(world, "history.volcanism")
                               : smooth01((heat_past(world) - ERUPT_FROM) / ERUPT_SPAN);
    // Craters come from the impact flux over each surface's age (src/rock/impacts.*):
    // the count's multiplier is the world file's own, else 1; a lid world
    // remade by its heat has a young surface (Venus's ~0.5 Gyr overturn), tides
    // keep one younger still (Europa's ~0.05 Gyr, Io's none). Plates set their
    // surfaces' ages in the history; air, water and wear do the rest there.
    k["craters"] = world.numbers.count("history.crater_density") ? physical(world, "history.crater_density") : 1;
    k["impact_rate"] = world.numbers.count("history.impact_rate") ? physical(world, "history.impact_rate") : 1;
    k["age_gyr"] = age;
    const double remade = smooth01((now + TIDAL_HEAT * tidal - RESURFACE_FROM) / RESURFACE_SPAN);
    const double young = LID_OVERTURN_GYR * std::exp(-tidal / TIDES_YOUNGER);
    k["surface_age_gyr"] = std::min(age, age + (young - age) * remade);
    const double no_lava_ice = 1 - smooth01(ice / LAVA_ICE);
    k["degradation"] = std::clamp(DEGRADE_MOON * std::pow(age / HEAT_AGE_GYR, 0.3) + 0.2 * ice +
                                      0.2 * smooth01(bar / 0.01), 0.0, 1.0);
    k["rays"] = std::min(0.5, RAYS_MOON * (1 + ice) * (1 - smooth01(bar / RAYS_AIR_BAR)));
    const double radius = physical(world, "body.radius_km");
    const double sulfur = smooth01((tidal - SULFUR_TIDES) / SULFUR_SPAN) * (1 - smooth01(ice / SULFUR_ICE));
    k["sulfur"] = sulfur;
    k["paterae"] = std::round(std::min(600.0, PATERAE_IO * radius / IO_KM * smooth01((tidal - SULFUR_TIDES) / PATERAE_SPAN)));
    k["volcanism"] = LAVA_MAX * erupted * (1 - plates) * no_lava_ice * (1 - SULFUR_HIDES_LAVA * sulfur);
    const double shell = smooth01((ice - SHELL_ICE) / SHELL_ICE_SPAN) * smooth01(tidal / SHELL_TIDES) *
                         (1 - smooth01((t0 - SHELL_MELTS_K) / SHELL_MELT_SPAN));
    k["lineae"] = std::round(std::min(600.0, LINEAE_EUROPA * std::pow(radius / EUROPA_KM, 0.6) * shell));
    // A sea frozen over is cracked by tides, by its own flow and by the seasons' cold.
    constexpr double SEA_CRACKS = 100, SEA_CRACKS_K = 274;   // on a frozen world of Earth's size; the mean below which seas freeze over (ours)
    const double under_air = mean_surface_k(physical(world, "star.insolation"), bar);
    k["ice_cracks"] = std::round(std::min(200.0, SEA_CRACKS * std::pow(radius / 6371, 0.6) * smooth01((SEA_CRACKS_K - under_air) / 12) *
                                                     smooth01(physical(world, "composition.water") / 0.05)));
    k["chaos"] = CHAOS_MAX * shell * smooth01(tidal / CHAOS_TIDES);
    k["nitrogen"] = NITROGEN_MAX * smooth01((NITROGEN_K - t0) / NITROGEN_SPAN) * smooth01(ice / 0.4) *
                    smooth01(radius / NITROGEN_KM);
    // A small airless body denser than rock and Mercury's core allow is a core
    // laid bare: iron-nickel is 7.9, and 3000 km of it is hardly squeezed.
    if (radius < 3000 && physical(world, "composition.atmosphere_bar") < 1e-3)
        k["metal"] = 0.8 * smooth01((3 * surface_gravity(world) / (4 * M_PI * 6.674e-11 * radius * 1e3) / 1000 - 6.2) / 1.2);
    k["tholins"] = THOLINS_MAX * smooth01((THOLINS_K - t0) / THOLINS_SPAN) *
                   smooth01(physical(world, "composition.atmosphere_bar") / THOLINS_BAR);
    k["flood_time"] = FLOOD_EARLY + FLOOD_SPAN * smooth01((now - 0.1) / 0.9);
    // Giant shields need a lid that stays put over its plume (Tharsis); a
    // moving one carries the volcanoes off as a chain (Hawaii), so plates of
    // any strength leave none.
    // The plumes' vigour under a lid that stays put (Tharsis); a moving one
    // carries the volcanoes off as a chain (Hawaii), so plates leave none.
    // Lava's darkness is its iron: the Moon's maria against its iron-poor
    // highlands; Mercury's smooth plains (~2 % FeO) barely differ from the rest.
    // Bright highlands floated out of a magma ocean, which only a small world's
    // low pressures let feldspar do; a larger one's crust is lava all through.
    k["mare_dark"] = MARE_DARK_MOON * std::clamp(crust_iron(world) / MARE_FEO_MOON, PLAINS_LEAST, 1.2) *
                     (1 - 0.7 * smooth01((physical(world, "body.gravity") - 2) / 4));
    k["shields"] = SHIELDS_MAX * smooth01((now - SHIELD_FROM) / SHIELD_SPAN) * (1 - smooth01(plates / SHIELDS_LID)) *
                   no_lava_ice;
    {
        const double g = physical(world, "body.gravity");
        const double density_gcc = 3 * g / (4 * M_PI * 6.674e-11 * radius * 1e3) / 1000;
        const double core = smooth01((density_gcc - CONTRACTION_ROCK_GCC) / CONTRACTION_CORE_SPAN);
        const bool episodic = regime_now(world) == Regime::Episodic;
        k["contraction"] = episodic ? 0.0
                                    : CONTRACTION_PER_KM * radius * (CONTRACTION_MANTLE + core) *
                                          (1 - std::exp(-age / CONTRACTION_GYR)) * (1 - smooth01(plates / SHIELDS_LID)) *
                                          no_lava_ice;
        k["tessera"] = episodic ? TESSERA_EPISODIC : 0.0;
    }
    k["rift"] = smooth01((now - RIFT_FROM) / RIFT_SPAN) * (1 - smooth01(plates / SHIELDS_LID));   // cracked off the bulge
    k["continents"] = plates;
    k["roughness"] = std::pow(MOON_GRAVITY / physical(world, "body.gravity"), ROUGH_GRAVITY_EXP) * (1 - ICE_SMOOTHS * ice);

    const double ins = physical(world, "star.insolation");
    const double t_air = mean_surface_k(world);
    const double weathered = 1 - std::exp(-age / WEATHERED_GYR);
    const double dust = DUST_MAX * weathered * smooth01(bar / DUST_AIR_BAR) * (1 - smooth01(water / DUST_WET_KM)) *
                        (1 - smooth01((bar - DUST_THICK_BAR) / DUST_THICK_SPAN));
    k["dust"] = dust;
    // Rust wants iron (Mars's crust all of it), an oxidising air, and more warmth
    // than an outer world's; the iron that hasn't rusted warms the rock's grey.
    const double iron = crust_iron(world);
    k["rust"] = dust * oxidising(world) * std::clamp(iron / 12, 0.0, 1.0) * smooth01((t_air - 100) / 80);
    k["iron"] = std::clamp(0.025 * iron, 0.0, 0.6);   // the Moon's place 0.2
    // Sunlight makes organics of methane in a cold reducing air, and they fall out.
    const auto gas = world.texts.find("composition.atmosphere");
    const bool methane_air = gas != world.texts.end() && gas->second == "ch4";
    k["organics"] = methane.km > 0 ? 1.0 :   // no oxygen lasts over methane
                    (1 - oxidising(world)) * smooth01((160 - t_air) / 50) * smooth01(bar / DUST_AIR_BAR) *
                    std::max(methane_air ? 1.0 : 0.0, smooth01(number(world, "composition.haze", 0) / 0.5));
    // Ice left in the sun loses its frost and keeps its dirt, a dark lag, the
    // faster the warmer (Callisto's); cold ice stays paler; a shell the tides keep young is frost.
    k["albedo"] = std::min(0.8, ROCK_ALBEDO + ICE_ALBEDO * ice + COLD_ICE_ALBEDO * ice * smooth01((COLD_ICE_K - t0) / 25) +
                                    SHELL_ALBEDO * shell + DUST_ALBEDO * dust + SULFUR_ALBEDO * sulfur);
    const double pole_k =
        surface_k_at(t_air, hadley_edge_deg(spin(world).rotation_h, ins), 1);
    if (spin(world).locked && (bar > CAPS_AIR_BAR || night_ice_km(world) > 0) && water < CAPS_DRY_KM) {
        // One cap, about midnight, out to where the ground stays frozen the year round.
        double mu = -1;
        while (mu < 1 && locked_k(t_air, bar, mu) < FROST_K)
            mu += 0.01;
        k["caps"] = mu <= -1 ? 0 : std::clamp(-std::asin(std::clamp(mu, -1.0, 1.0)) * 180 / M_PI, 3.0, 89.0);
    } else {
        // Water's frost gathers at the poles only where it is warm enough to
        // travel there: past ~120 K ice stays put wherever it lies.
        const double water_frost = bar > CAPS_AIR_BAR && water < CAPS_DRY_KM && pole_k < FROST_K
                                       ? 30 * smooth01((FROST_K - pole_k) / FROST_SPAN_K) * smooth01((t_air - 110) / 40)
                                       : 0;
        // The air's own: down to where the ground is as warm as its frost point.
        double air_frost = 0;
        if (const double point = condenses_k(gas_of(world), bar); bar > AIR_FROST_BAR && *gas_of(world).name && water < CAPS_DRY_KM) {
            const double hadley = hadley_edge_deg(spin(world).rotation_h, ins);
            while (air_frost < 80 && surface_k_at(t_air, hadley, std::sin((90 - air_frost) * M_PI / 180)) < point)
                air_frost += 0.5;
        }
        const double frost = std::max(water_frost, air_frost);
        k["caps"] = frost > 0.5 ? 90 - frost : 0;
    }
    k["clouds"] = CLOUDS_MAX * smooth01(water / CLOUDS_WET_KM) * smooth01(bar / CLOUDS_AIR_BAR);
    k["dust_storms"] = std::round(STORMS_MAX * dust * (1 - smooth01(bar / STORMS_THICK_BAR)));
    // Water once ran on a world dry now: its valleys, and its old seas'
    // beds as salt flats (step 5).
    const double ran = weathered * smooth01(bar / DUST_AIR_BAR) * (1 - smooth01(water / DUST_WET_KM)) *
                       smooth01((t0 - VALLEYS_WARM_K) / VALLEYS_SPAN_K) * (1 - smooth01((t_air - VALLEYS_HOT_K) / VALLEYS_HOT_SPAN));
    k["valleys"] = VALLEYS_MAX * ran;
    k["salt"] = ran;
    k["dried_gyr"] = age - std::min(DRIED_BY_GYR, 0.5 * age);   // its water went early, with its air
    k["erosion"] = smooth01(weather_km(water, methane.km > 0) / EROSION_WET_KM) * smooth01(bar / EROSION_AIR_BAR);
    return k;
}

namespace {
constexpr double DECK_FROM_VISIBLE = 0.3, DECK_SPAN = 0.25;     // a deck where under ~30% of the ground shows
constexpr double DECK_HAZE_FROM = 0.4, DECK_HAZE_SPAN = 0.2;    // a haze-dominated veil stays a veil (Titan)
constexpr double DECK_TOP_K = 196.6;                            // a bright deck's effective K at Earth's light (Venus ~231)
constexpr double SULFURIC_FROM_K = 180;
// Cloud needs air cool enough to condense in. At the 0.1 to 1 bar a deck's tops
// sit at, water does under 320 to 373 K and sulfuric acid not much hotter; the
// air up there is about as warm as the world would be without any (ours).
constexpr double SKY_CLEARS_K = 350, SKY_CLEARS_SPAN = 100;

bool water_cloud_only(const World &world)
{
    const std::string gas = gas_of(world).name;
    return gas.empty() || gas == "n2" || gas == "o2";
}

// Whether the upper air is cool enough for cloud, 0..1.
double sky_clouds(const World &world)
{
    return 1 - smooth01((mean_surface_k(physical(world, "star.insolation"), 0) - SKY_CLEARS_K) / SKY_CLEARS_SPAN);
}

// A bar of steam is enough for a thick deck of cloud (Chaverot et al. 2023).
double steam_cloud_tau(const World &world)
{
    return is_giant(world) ? 0 : 6 * smooth01(vapour_share(world) * physical(world, "composition.atmosphere_bar")) * sky_clouds(world);
}

double deck_top_k(const World &world) { return DECK_TOP_K * std::pow(physical(world, "star.insolation"), 0.25); }
}   // namespace

double deck_weight(const World &world)
{
    if (is_giant(world) || !is_rocky(world))
        return 0;
    // Nitrogen, oxygen and Earth's mix can only cloud over with water: without
    // any, a deep sky of them stays clear, blue-white with its own scattering.
    if (water_cloud_only(world) && physical(world, "composition.water") <= 1e-4 && steam_share(world) <= 0)
        return 0;
    // The air's own veil: a hydrogen envelope's deck is the giant's, not this.
    const Visibility v = surface_visibility(world);
    return smooth01((DECK_FROM_VISIBLE - std::exp(-2 * v.tau)) / DECK_SPAN) *
           (1 - smooth01((v.haze_share - DECK_HAZE_FROM) / DECK_HAZE_SPAN)) * (1 - v.envelope) * sky_clouds(world);
}

std::string derive_giant_family(const World &world)
{
    if (deck_weight(world) <= 0)
        return "";
    const std::string gas = gas_of(world).name;
    if (steam_share(world) > 0.5 || gas == "h2o" || water_cloud_only(world))
        return "water";   // steam's own cloud, white; and all that nitrogen air can make
    const bool sulfur_air = gas == "co2" || gas == "so2";
    return sulfur_air && deck_top_k(world) > SULFURIC_FROM_K ? "sulfuric" : "";
}

// A giant's own weather. Its mass, heat and haze lean it (ours: Jupiter's bold
// belts and eastward equator, Saturn's calm, the ice giants' faint bands and
// westward equators); what a planet's history decides, and no law we have
// gives, is drawn from its seed, always in this order.
static void giant_weather(const World &world, double mass, double emitted, std::map<std::string, double> &k)
{
    uint64_t s = uint64_t(part_seed(world, "weather")) ^ 0x77656174686572ULL;   // "weather"
    auto draw = [&s](double a, double b) {   // SplitMix64
        uint64_t z = (s += 0x9e3779b97f4a7c15ULL);
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL, z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        return a + (b - a) * double((z ^ (z >> 31)) >> 11) * (1.0 / 9007199254740992.0);
    };
    auto log_draw = [&](double a, double b) { return std::exp(draw(std::log(a), std::log(b))); };
    // 0 an ice giant, whose winds run shallow; 1 a gas giant, deep hydrogen: Uranus 0, Saturn 0.8, Jupiter 1.
    const double gas = smooth01(std::log10(std::max(mass, 1e-6) / 0.04) / 1.2);
    const double x = std::log10(std::max(emitted, 1e-6));
    k["haze"] = std::clamp(k["haze"] + draw(-0.08, 0.1), 0.0, 0.8);
    // What it emits stirs it: far less than Jupiter's leaves fine calm bands, more adds little.
    k["turbulence"] = std::clamp(0.78 + (x < 0 ? 0.6 : 0.06) * x + draw(-0.1, 0.06), 0.25, 0.95);
    k["detail"] = std::clamp(0.3 + 0.6 * (k["turbulence"] - 0.25) + draw(-0.08, 0.12), 0.2, 0.9);
    k["band_contrast"] = std::clamp((0.25 + 0.75 * gas) * (1 - 0.9 * std::max(k["haze"] - 0.2, 0.0)) * draw(0.6, 1.0), 0.12, 1.0);
    const double east = log_draw(0.8, 4), west = -log_draw(0.3, 1.8);
    // A locked giant's day side drives one broad eastward jet (Showman and Polvani 2011).
    k["equator"] = spin(world).locked ? std::max(east, 2.0) : west + (east - west) * gas;
    k["equator_width"] = std::clamp(22 - 5 * gas + draw(-6, 8), 8.0, 30.0);
    k["jet_speed"] = std::clamp((240 - 135 * gas) * log_draw(0.75, 1.4), 60.0, 300.0);
    if (spin(world).locked) {
        // The hotter, the faster gas cools before the wind can carry its heat
        // round, so the more day and night differ; 700 to 2000 K, ours.
        const double top = 165 * std::pow(emitted, 0.25);
        k["day_night"] = 0.25 + 0.75 * smooth01((top - 700) / 1300);
    }
    k["asymmetry"] = draw(0, 0.45);
    k["band_variety"] = draw(0.15, 0.7);
    k["jet_jitter"] = draw(0.1, 0.4);
    k["palette_contrast"] = draw(0.9, 1.25);
    k["polar_dark"] = draw(0.15, 0.8);
    k["eddy_size"] = log_draw(0.7, 1.8);
    k["vortices"] = std::floor(draw(8, 24 + 40 * gas));
    // The planet-wide waves of a hot locked giant leave storms little room.
    k["storms"] = std::floor(draw(0, 3.999) * (0.4 + 0.6 * gas) * (1 - 0.8 * (k.count("day_night") ? k["day_night"] : 0.0)));
    k["storm_scale"] = log_draw(0.5, 1.7);
    k["storm_tone"] = draw(-0.8, 0.8);
    k["storm_chroma"] = draw(0, 1) * gas;
    const double breaks = draw(0, 1);   // plumes need heat from inside
    k["outbreaks"] = breaks < 0.6 * k["activity"] ? 1 : 0;
    k["wave_trains"] = std::floor(draw(0, 2.999));
    k["polar_north"] = std::floor(draw(0, 3.999)), k["polar_south"] = std::floor(draw(0, 3.999));
}

std::map<std::string, double> derive_giant_knobs(const World &world)
{
    // Jupiter = 1 throughout. What the world emits goes as T^4 at its cloud
    // tops; its internal heat is giant_inner_heat's.
    constexpr double JUPITER_K = 165;
    std::map<std::string, double> k;
    const double deck = deck_weight(world);
    const double lit = world.numbers.count("star.insolation") ? giant_top_k(world)
                                                              : 150;   // the model's default
    // A deck's tops go from the giant's toward a bright deck's as it forms.
    const double top = world.numbers.count("giant.temperature") ? physical(world, "giant.temperature")
                                                                : lit + (deck_top_k(world) - lit) * deck;
    if (deck > 0)
        k["temperature"] = top;
    const double r = physical(world, "body.radius_km") / JUPITER_KM;
    const double g = world.numbers.count("body.radius_km") || world.numbers.count("body.gravity") ? surface_gravity(world) : JUPITER_G;
    const double emitted = std::pow(top / JUPITER_K, 4);
    const double inner = giant_inner_heat(g / JUPITER_G * r * r, physical(world, "body.age_gyr"));
    // More power, stronger eddies; more of it from inside, more plumes;
    // cold tops and weak gravity (a tall atmosphere) carry more haze above
    // the clouds (Saturn, the ice giants).
    k["turbulence"] = std::clamp(0.78 + 0.12 * std::log10(emitted), 0.2, 0.95);
    k["activity"] = std::clamp(0.5 + 0.2 * std::log2(inner / emitted), 0.1, 0.9);
    // Strong convection keeps the haze thin (Neptune against Uranus): the
    // haze above Jupiter's grows less the more active the world is.
    const double act = world.numbers.count("giant.activity") ? physical(world, "giant.activity") : k["activity"];
    const double more = 0.4 * smooth01((JUPITER_K - top) / 70) + 0.2 * smooth01((20 - g) / 12);
    k["haze"] = std::clamp(0.2 + more * (1 - 0.8 * smooth01((act - 0.5) / 0.4)), 0.0, 0.9);
    // The white cirrus over the deck is ice (ammonia, then water): none forms
    // in air hotter than ~400 K, and a clear or alkali giant is cloudless.
    const double icy = 1 - smooth01((top - 300) / 150);
    k["cirrus"] = 0.3 * icy;
    // Past the methane's own frost point (Neptune, 72 K), as white as the world is stirred from inside: Uranus hardly is.
    k["cirrus"] += 0.6 * (1 - smooth01((top - 75) / 20)) * smooth01((act - 0.4) / 0.4);
    k["plume_bright"] = 0.7 * icy;   // so its plumes bring up no white ice either
    k["oval_white"] = 0.4 * icy;     // nor its storms
    if (deck > 0) {   // a thin deck is nearly a plain veil, so it fades in
        k["band_contrast"] = 0.7 * deck;
        k["detail"] = 0.6 * deck;
        // Steam soaks up the light at noon, and its cloud gathers in the dark: by
        // day a locked world's sky is clear (Turbet et al. 2021).
        if (const double vapour = smooth01((vapour_share(world) - 0.3) / 0.4); vapour > 0) {
            if (spin(world).locked)
                k["day_night"] = deck * vapour;
            // Nor does sunlight make a haze of it, and its belts open onto clear gas.
            k["haze"] += (std::max(0.08, 0.9 * (1 - deck)) - k["haze"]) * vapour;
            k["band_contrast"] += (deck - k["band_contrast"]) * vapour;
            if (!spin(world).locked)
                k["detail"] += (0.85 * deck - k["detail"]) * vapour;
        }
        k["haze"] = std::max(k["haze"], 0.9 * (1 - deck));
    } else if (world.numbers.count("body.radius_km") && envelope_share(world) > 0) {
        giant_weather(world, g / JUPITER_G * r * r, emitted, k);
    }
    return k;
}

double mean_surface_k(double insolation, double atmosphere_bar)
{
    static const double tau_1bar = (std::pow(EARTH_MEAN_K / AIRLESS_K, 4) - 1) / 0.75;
    const double tau = tau_1bar * std::pow(std::max(atmosphere_bar, 0.0), GREENHOUSE_EXPONENT);
    return AIRLESS_K * std::pow(insolation, 0.25) * std::pow(1 + 0.75 * tau, 0.25);
}

double giant_inner_heat(double mass_jupiters, double age_gyr)
{
    const double m = std::max(mass_jupiters, 1e-6);
    return std::pow(m, m < 1 ? 0.9 : 1.5) * std::pow(HEAT_AGE_GYR / std::max(age_gyr, 0.01), 1.25);
}

double giant_top_k(double insolation, double mass_jupiters, double age_gyr)
{
    const double lit = std::pow(GIANT_LIT_K, 4) * std::max(insolation, 0.0);
    const double inner = std::pow(JUPITER_INNER_K, 4) * giant_inner_heat(mass_jupiters, age_gyr);
    return std::clamp(GIANT_TOP_OVER_EFFECTIVE * std::pow(lit + inner, 0.25), 50.0, 2000.0);
}

double giant_top_k(const World &world)
{
    const double r = physical(world, "body.radius_km") / JUPITER_KM;
    return giant_top_k(physical(world, "star.insolation"), surface_gravity(world) / JUPITER_G * r * r,
                       physical(world, "body.age_gyr"));
}

double hadley_edge_deg(double rotation_h, double insolation)
{
    return std::clamp(30.0 * std::pow(rotation_h / 24.0, 0.35) * std::pow(insolation, 0.1), 10.0, 85.0);
}

double weather_km(double sea_km, bool methane) { return methane ? std::max(sea_km, CLIMATE_WATER_KM) : sea_km; }

double climate_weight(double water_km, double mean_k)
{
    return smooth01(water_km / CLIMATE_WATER_KM) * (1 - smooth01((mean_k - BOIL_FROM_K) / BOIL_SPAN_K));
}

double lapse_k_per_km(double atmosphere_bar) { return LAPSE_K_KM * smooth01(atmosphere_bar / LAPSE_FULL_BAR); }

double envelope_share(double radius_km) { return smooth01((radius_km - ENVELOPE_FROM_KM) / ENVELOPE_SPAN_KM); }

double envelope_share(const World &world)
{
    if (auto it = world.numbers.find("composition.envelope"); it != world.numbers.end())
        return std::clamp(it->second, 0.0, 1.0);
    const double R = number(world, "body.radius_km", 0);
    if (!world.numbers.count("body.gravity") && !world.numbers.count("body.density"))   // size alone: what most such worlds are
        return envelope_share(R / std::pow(std::clamp(physical(world, "star.insolation"), 0.01, 1e4), VALLEY_LIGHT_EXP));
    const double r = R / EARTH_RADIUS_KM, mass = surface_gravity(world) / EARTH_G * r * r;
    const double puff = r / std::pow(std::max(mass, 1e-9), MASS_RADIUS_EXP);
    const double light = smooth01((puff - PUFF_FROM) / PUFF_SPAN) * smooth01((R - TOO_SMALL_KM) / TOO_SMALL_SPAN_KM);
    return 1 - (1 - light) * (1 - smooth01((R - ALL_GAS_FROM_KM) / ALL_GAS_SPAN_KM));
}

double surface_gravity(const World &world)
{
    if (auto it = world.numbers.find("body.gravity"); it != world.numbers.end())
        return it->second;
    const auto size = world.numbers.find("body.radius_km");
    const double R = size == world.numbers.end() ? 1737 : size->second, r = R / EARTH_RADIUS_KM;
    if (auto it = world.numbers.find("body.density"); it != world.numbers.end())
        return G_PER_RHO_KM * it->second * R;
    if (size == world.numbers.end())
        return MOON_G;
    // Rock and iron: 3.3 g/cm^3 unsqueezed, Mars 3.9, Earth 5.5, then
    // squeezed as R = M^0.27 has it; ice in the crust stands for ice within.
    double rho = r < 1 ? 3.3 + 2.2 * r * r : 5.5 * std::pow(r, 1 / MASS_RADIUS_EXP - 3);
    const double t0 = mean_surface_k(physical(world, "star.insolation"), 0);
    const double ice = 0.7 * number(world, "composition.ice", ICE_MAX * smooth01((ICE_LINE_K - t0) / ICE_LINE_SPAN_K));
    rho = 1 / ((1 - ice) / rho + ice / 1.0);
    const double rock_mass = rho / 5.5 * r * r * r;
    // Under an envelope: M = 2.69 R^0.93 (Weiss & Marcy 2014) to ~4 Earth
    // radii, then up to Jupiter's 318 at 11.2.
    const double gas_mass = r < 4 ? 2.69 * std::pow(r, 0.93)
                                  : std::exp(std::log(9.76) + (std::log(318.0) - std::log(9.76)) *
                                                                  std::min(std::log(r / 4) / std::log(11.22 / 4), 1.0));
    const double e = envelope_share(world);
    const double mass = std::exp((1 - e) * std::log(rock_mass) + e * std::log(gas_mass));
    return EARTH_G * mass / (r * r);
}

double crater_transition_km(double gravity) { return 20 * MOON_G / gravity; }

double deepest_crater_km(double gravity) { return DEEPEST_CRATER_KM * std::pow(gravity / MOON_G, 0.7); }

Visibility surface_visibility(const World &world)
{
    Visibility v;
    double bar = number(world, "composition.atmosphere_bar", 0), haze = number(world, "composition.haze", 0);
    v.tau = clear_tau(world) + bar * haze + steam_cloud_tau(world);
    v.envelope = envelope_share(world);
    v.visible = std::exp(-2 * v.tau) * (1 - v.envelope);
    v.haze_share = v.tau > 0 ? bar * haze / v.tau : 0;
    return v;
}

double escape_q(double g, double r_km, double insolation)
{
    return 2 * g * r_km / 1000 / mean_surface_k(insolation, 0);
}

double crust_iron(const World &world)
{
    if (auto it = world.numbers.find("composition.crust_iron"); it != world.numbers.end())
        return it->second;
    // Close in, the iron went to the core (Mercury); far out, more of it
    // stayed oxidised in the mantle (Mars).
    const double L = std::log10(std::max(physical(world, "star.insolation"), 1e-6));
    return std::clamp(8 - 6 * smooth01((L - 0.3) / 0.5) + 10 * smooth01((-L - 0.1) / 0.3), 0.0, 25.0);
}

namespace {

// What a world could have held in its early epochs, and how it lost it.
struct Early {
    double water_km, air_bar, by_escape, boiled, aged;
};
Early early(const World &world)
{
    const double S = physical(world, "star.insolation"), R = physical(world, "body.radius_km");
    const double big = smooth01((R - 1500) / 1500);   // a world large enough to have had air and seas
    Early e;
    e.water_km = 0.5 * smooth01((2.5 - S) / 1.5) * big;
    e.air_bar = 1.0 * big;
    e.by_escape = 1 - smooth01((escape_q(physical(world, "body.gravity"), R, S) - 0.15) / 0.2);
    e.boiled = smooth01((mean_surface_k(world) - 340) / 40);
    e.aged = smooth01(physical(world, "body.age_gyr") / 1);
    return e;
}

}   // namespace

double water_lost_km(const World &world)
{
    if (auto it = world.numbers.find("history.water_lost"); it != world.numbers.end())
        return it->second;
    const Early e = early(world);
    return std::max(0.0, e.water_km * std::max(e.by_escape, e.boiled) * e.aged - physical(world, "composition.water"));
}

double air_lost_bar(const World &world)
{
    if (auto it = world.numbers.find("history.air_lost"); it != world.numbers.end())
        return it->second;
    const Early e = early(world);
    return std::max(0.0, e.air_bar * e.by_escape * e.aged - physical(world, "composition.atmosphere_bar"));
}

double air_molar_mass(const World &world)
{
    const Gas &gas = gas_of(world);
    if (!*gas.name && is_giant(world) && !is_rocky(world))
        return 2.3;
    const double steam = steam_share(world);
    return (1 - steam) * gas.molar_mass + steam * gas_of("h2o").molar_mass;
}

double scale_height_km(const World &world, double t_k)
{
    return 8.314 * t_k / (air_molar_mass(world) / 1000 * surface_gravity(world)) / 1000;
}

double life(const World &world)
{
    if (methane_sea(world).km > 0 || brine_shift_k(world) > 0)
        return 0;   // the only life here is in water, and breathes out oxygen, which ammonia doesn't outlast
    if (auto it = world.numbers.find("history.life"); it != world.numbers.end())
        return std::clamp(it->second, 0.0, 1.0);
    return smooth01((physical(world, "body.age_gyr") - LIFE_FROM_GYR) / LIFE_SPAN_GYR);
}

std::string derive_report(const World &given)
{
    const World world = settled(given);
    std::string out;
    char line[256];
    auto add = [&](const char *fmt, auto... args) {
        std::snprintf(line, sizeof line, fmt, args...);
        out += line;
        out += '\n';
    };
    const bool rocky = is_rocky(world);
    const bool giant = is_giant(world);
    const double insolation = number(world, "star.insolation", 1);
    const double radius = number(world, "body.radius_km", 0);
    const Visibility vis = surface_visibility(world);

    add("%-26s %s", "world", world.name.c_str());
    add("%-26s %s", "kind", rocky ? (giant ? "rocky, under a giant's deck" : "rocky") : giant ? "giant" : "empty");
    add("%-26s %.4g (Earth = 1)", "insolation", insolation);
    add("%-26s %.0f km", "radius", radius);
    add("%-26s %.3f (%s)", "hydrogen envelope", vis.envelope, world.numbers.count("composition.envelope") ? "set" : "derived");
    if (radius > 0)
        add("%-26s %.3g m/s^2 (%s; %.2g g/cm^3)", "gravity", surface_gravity(world),
            world.numbers.count("body.gravity") ? "set" : "derived", surface_gravity(world) / (G_PER_RHO_KM * radius));
    const Spin sp = spin(world);
    auto from = [](bool set) { return set ? "set" : "derived"; };
    add("%-26s %.4g h (%s)", "day", sp.rotation_h, from(sp.rotation_set));
    add("%-26s %.4g deg (%s)", "tilt", sp.obliquity_deg, from(sp.obliquity_set));
    add("%-26s %.4g d (%s)", "year", sp.year_days, from(world.numbers.count("body.year_days") > 0));
    add("%-26s %s (%s)", "tidally locked", sp.locked ? "yes" : "no", from(sp.locked_set));
    if (rocky) {
        const Conditions c = conditions(world);
        add("%-26s %.0f K", "mean surface (conditions)", c.mean_k);
        add("%-26s %.4g h", "solar day", c.solar_day_h);
        add("%-26s %.0f K at the equator", "daily swing", c.daily_swing_k);
        add("%-26s %.0f K at 45 deg", "seasonal swing", seasonal_swing_k(world, c, 45));
        add("%-26s %.1f m/s", "surface wind", c.wind_ms);
        if (c.boiling_k > 0)
            add("%-26s %.0f K", "water boils at",
                brine_shift_k(world) > 0 ? brine_boils_k(number(world, "composition.ammonia", 0), c.boiling_k) : c.boiling_k);
        else
            add("%-26s %s", "water boils at",
                number(world, "composition.atmosphere_bar", 0) > 1 ? "no liquid: past the critical point"
                                                                    : "no liquid: below the triple point");
        add("%-26s %.3g FeO wt%% (%s)", "crust iron", crust_iron(world), from(world.numbers.count("composition.crust_iron") > 0));
        add("%-26s %.2f (%s)", "life", life(world), from(world.numbers.count("history.life") > 0));
        add("%-26s %.3g km (%s)", "water lost", water_lost_km(world), from(world.numbers.count("history.water_lost") > 0));
        add("%-26s %.3g bar (%s)", "air lost", air_lost_bar(world), from(world.numbers.count("history.air_lost") > 0));
        const char *tec = from(world.numbers.count("history.tectonics") > 0);
        add("%-26s %s (%s)", "regime then", regime_name(regime_basement(world)), tec);
        add("%-26s %s (%s)", "regime now", regime_name(regime_now(world)), tec);
        const auto rk = derive_rock_knobs(world);
        if (rk.at("shields") > 0)
            add("%-26s %.2g (rock.shields)", "plumes' vigour", rk.at("shields"));
        if (rk.at("contraction") > 0)
            add("%-26s ~%.2g km of radius (thrust scarps)", "contraction", rk.at("contraction"));
        if (rk.at("tessera") > 0)
            add("%-26s %.0f%% of the surface", "tessera", 100 * rk.at("tessera"));
    }
    if (rocky) {
        add("%-26s %.3g (haze %.0f%%)", "optical depth of the air", vis.tau, 100 * vis.haze_share);
        add("%-26s %.1f%%", "surface seen", 100 * vis.visible);
        if (vis.visible < 0.999)
            add("%-26s %s", "seen through", (giant || vis.envelope > 0) && vis.visible < 0.99 ? "the flow's cloud deck" : "a plain veil");
        const double mean_k = mean_surface_k(world);
        const double hadley = hadley_edge_deg(sp.rotation_h, insolation);
        const double eq = surface_k_at(mean_k, hadley, 0), pole = surface_k_at(mean_k, hadley, 1);
        add("%-26s %.0f K (equator %.0f, poles %.0f)", "mean surface temperature", mean_k, eq, pole);
        if (const double model = rock::model_mean_k(rocky_description(world)); model > 0)
            add("%-26s %.0f K (with Earth's 30%% land, evenly; the bake's own coasts move it)", "climate model mean", model);
        if (1.57 * hadley < 85)
            add("%-26s %.1f deg; storm tracks near %.0f deg", "Hadley cell edge", hadley, 1.57 * hadley);
        else
            add("%-26s %.1f deg; no storm tracks", "Hadley cell edge", hadley);
        const double water = number(world, "composition.water", 0);
        if (const MethaneSea m = methane_sea(world); m.km > 0)
            add("%-26s %.3g km, boils at %.0f K", "methane seas", m.km, m.boils_k);
        else if (number(world, "composition.methane", 0) > 0)
            add("%-26s %s", "doubtful", "methane is no liquid here: it wants 91 to ~115 K and over 0.12 bar");
        const double shift = brine_shift_k(world);
        if (shift > 0)
            add("%-26s %.0f%%: freezes at %.0f K", "ammonia in the sea", 100 * number(world, "composition.ammonia", 0), 273.15 - shift);
        if (const MethaneSea m = methane_sea(world); m.km > 0)
            add("%-26s %.2f (methane %.3g km)", "climate weight", climate_weight(weather_km(m.km, true), mean_k * m.to_water), m.km);
        else
            add("%-26s %.2f (water %.3g km)", "climate weight", climate_weight(water, mean_k + shift), water);
        add("%-26s %.2f", "heat darkening", smooth01((mean_k - 500) / 500));
        add("%-26s equator %.2f, poles %.2f", "molten", smooth01((eq - 1150) / 300), smooth01((pole - 1150) / 300));
        auto glow = blackbody_glow(eq);
        if (glow[0] > 1e-4)
            add("%-26s %.3g %.3g %.3g (white under the Sun = 1)", "glow at the equator, rgb", glow[0], glow[1],
                glow[2]);
        const double air = number(world, "composition.atmosphere_bar", 0);
        if (steam_share(world) > 0)
            add("%-26s %.4g bar, its seas' (%.0f%% of the air)", "steam", steam_share(world) * air, 100 * steam_share(world));
        add("%-26s %.2g K a km above the mean surface", "lapse rate", lapse_k_per_km(world));
        const double g = surface_gravity(world);
        add("%-26s %.0f km; basins relax toward %.1f km deep", "complex craters from", crater_transition_km(g),
            deepest_crater_km(g));
        // Impacts in time (rock/impacts.hpp): the surface's age, the smallest
        // crater the air lets through, and the craters over 20 km the flux
        // gives it before the world wears them (the bake's own record).
        const auto rv = rocky_description(world).values;
        auto knob = [&](const char *k, double fallback) {
            auto it = rv.find(k);
            return it == rv.end() ? fallback : it->second;
        };
        const double age = knob("age_gyr", 4.5), surface = knob("surface_age_gyr", -1) >= 0 ? knob("surface_age_gyr", -1) : age;
        const double rate = knob("impact_rate", 1), smallest = rock::smallest_crater_km(air, g);
        const double body_km = number(world, "body.radius_km", 1737);
        const double over20 = 4 * M_PI * body_km * body_km *
                              std::min(rate * rock::n1_exposed_per_km2(knob("continents", 0) > 0 ? age : surface, age), rock::saturation_n1_per_km2()) *
                              knob("craters", 1) * std::pow(20.0, -knob("crater_slope", 2)) *
                              rock::air_survival_share(20, smallest);
        if (knob("continents", 0) > 0)   // plates: each place's own, from the history
            add("%-26s by place, 0 to %.1f Gyr (the history's: young sea floor, old cratons)", "surface age", age);
        else
            add("%-26s ~%.1f Gyr", "surface age", surface);
        if (smallest > 0)
            add("%-26s %.2g km (air)", "smallest crater", smallest);
        add("%-26s ~%.0f before wear", "craters over 20 km", over20);
    }
    if (giant) {
        flow::GiantDescription d = giant_description(world);
        flow::GiantOptions o = flow::derive_giant(d);
        auto t = d.values.find("temperature");
        const double top = t == d.values.end() ? 150 : t->second;
        add("%-26s %.0f K%s", "cloud-top temperature", top,
            world.numbers.count("giant.temperature") ? "" : " (from its light, mass and age)");
        add("%-26s %s", "cloud family", o.family.c_str());
        add("%-26s %d a hemisphere", "jets", o.jets);
        add("%-26s %.3g rad", "deformation radius", o.deformation);
        auto glow = blackbody_glow(top);
        if (glow[0] > 1e-4)
            add("%-26s %.3g %.3g %.3g", "glow, rgb", glow[0], glow[1], glow[2]);
        out += "gasgiant options           " + o.options + "\n";
    }
    // The knobs: each derived from the physical keys, or set by the file.
    auto knob_lines = [&](const char *prefix, const std::map<std::string, double> &derived,
                          const std::map<std::string, double> &used) {
        for (const auto &[key, v] : used) {
            const std::string full = std::string(prefix) + key;
            const bool set = world.numbers.count(full) > 0;
            if (set || derived.count(key))
                add("%-26s %.4g (%s)", full.c_str(), v, set ? "set" : "derived");
        }
    };
    if (rocky)
        knob_lines("rock.", derive_rock_knobs(world), rocky_description(world).values);
    if (giant)
        knob_lines("giant.", derive_giant_knobs(world), giant_description(world).values);
    if (number(world, "giant.rings", 0) >= 1 || number(world, "body.ring", 0) > 0) {
        flow::Ring r = flow::make_ring(giant_description(world));
        add("%-26s %.2f to %.2f planet radii (Roche limit %.2f), ice %.2f", "ring", r.inner, r.outer, r.roche,
            r.ice);
    }
    return out;
}

}   // namespace ecumene
