#include "core/air.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

#include "core/bake.hpp"
#include "core/conditions.hpp"
#include "core/derive.hpp"

namespace ecumene {

namespace {

constexpr double AIRLESS_K = 255, EARTH_MEAN_K = 288, EARTH_G = 9.81, EARTH_CP = 1004;
constexpr double CLEAR_TAU_PER_BAR = 0.1;   // Earth's air, down and out

// Triple and critical points: standard values (CO2's from the NIST WebBook).
// Heats of sublimation: CO2's 27.2 kJ/mol is published (SOURCES.md, Air); the
// others are rounded handbook figures, not yet checked against a source.
// Strengths. Air: Earth's 33 K at 1 bar, and bar^0.9. Nitrogen and oxygen:
// Earth's traces under more of them only broaden (twice the nitrogen, +4 to
// 5 K: Goldblatt et al. 2009), then nitrogen's own collisions (Titan's ~94 K).
// CO2: Mars (207 K) and Venus (~740 K) from one curve. Hydrogen: collisions
// alone, 40 bar keeping an Earth's surface liquid at a hundredth of its light
// (Pierrehumbert & Gaidos 2011). Steam: opaque from ~0.1 bar (Goldblatt et al. 2013).
const Gas GASES[] = {
    //name  mass  cp     str  thin thick  coll  cold   ray   veil                   ox  triple point     critical point  subl.
    {"",    29,   1004,  1,   0.9, 0.9,   0,     false, 1.0,  {0.45, 0.62, 1.0},    1,  63.15, 0.125,    126.2, 33.9,    830},
    {"n2",  28,   1040,  1,   0.9, 0.25,  0.01,  true,  1.0,  {0.45, 0.62, 1.0},    1,  63.15, 0.125,    126.2, 33.9,    830},
    {"o2",  32,   918,   1,   0.9, 0.25,  0.002, true,  0.77, {0.42, 0.62, 1.0},    2,  54.36, 0.0015,   154.6, 50.4,    1100},
    {"co2", 44,   844,   1.5, 0.81, 0.81, 0,     false, 1.65, {0.50, 0.65, 0.95},   2,  216.6, 5.18,     304.1, 73.8,    3140},
    {"h2o", 18,   1900,  8,   0.9, 0.9,   0,     false, 1.1,  {0.72, 0.86, 1.0},    2,  273.16, 0.00611, 647.1, 220.6,   6140},
    {"ch4", 16,   2200,  0.8, 0.8, 0.6,   0.01,  true,  3.9,  {0.22, 0.60, 0.80},   0,  90.7,  0.117,    190.6, 46.0,    1170},
    {"nh3", 17,   2100,  3,   0.9, 0.8,   0,     false, 3.3,  {0.62, 0.70, 0.90},   0,  195.4, 0.0609,   405.4, 113.0,   3750},
    {"so2", 64,   640,   2,   0.9, 0.8,   0,     false, 3.5,  {0.80, 0.78, 0.60},   2,  197.7, 0.0167,   430.6, 78.8,    4200},
    {"h2",  2.3,  14300, 0,   0.9, 0.9,   0.21,  false, 2.6,  {0.45, 0.62, 1.0},    0,  13.8,  0.0704,   33.1,  13.0,    124},
};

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

const char *STEAM = "air.steam_bar";   // set by settled(), never a file's key
const char *NIGHT_ICE = "(night ice)";   // km of it, over the world

}   // namespace

bool known_gas(const std::string &name)
{
    for (const Gas &g : GASES)
        if (name == g.name)
            return true;
    return false;
}

const Gas &gas_of(const std::string &name)
{
    for (const Gas &g : GASES)
        if (name == g.name)
            return g;
    return GASES[0];
}

std::vector<std::string> gas_names()
{
    std::vector<std::string> n;
    for (const Gas &g : GASES)
        if (*g.name)
            n.push_back(g.name);
    return n;
}

const Gas &gas_of(const World &world)
{
    auto it = world.texts.find("composition.atmosphere");
    return gas_of(it == world.texts.end() ? "" : it->second);
}

double saturation_bar(const Gas &g, double t)
{
    if (t >= g.critical_k)
        return std::numeric_limits<double>::infinity();
    if (t < g.triple_k)
        return g.triple_bar * std::exp(-g.sublimation_k * (1 / std::max(t, 1.0) - 1 / g.triple_k));
    // ln p against 1/T is close to a line from the triple to the critical point.
    const double s = (1 / g.triple_k - 1 / t) / (1 / g.triple_k - 1 / g.critical_k);
    return g.triple_bar * std::exp(s * std::log(g.critical_bar / g.triple_bar));
}

double condenses_k(const Gas &g, double bar)
{
    if (bar <= 0)
        return 0;
    if (bar >= g.critical_bar)
        return g.critical_k;
    if (bar < g.triple_bar)
        return 1 / (1 / g.triple_k - std::log(bar / g.triple_bar) / g.sublimation_k);
    const double s = std::log(bar / g.triple_bar) / std::log(g.critical_bar / g.triple_bar);
    return 1 / (1 / g.triple_k - s * (1 / g.triple_k - 1 / g.critical_k));
}

double mean_surface_k(double insolation, double bar, const Gas &g, double gravity, double steam_bar)
{
    static const double earth = (std::pow(EARTH_MEAN_K / AIRLESS_K, 4) - 1) / 0.75;
    const double bare = AIRLESS_K * std::pow(insolation, 0.25);
    bar = std::max(bar, 0.0);
    double tau = earth * g.strength * std::pow(bar, bar < 1 ? g.thin : g.thick);
    tau += g.collisions * bar * bar * EARTH_G / std::max(gravity, 0.01) *
           (g.collisions_need_cold ? std::min(1.0, std::pow(90 / std::max(bare, 1.0), 2)) : 1.0);
    if (steam_bar > 0) {
        const Gas &h2o = gas_of("h2o");
        tau += earth * h2o.strength * std::pow(steam_bar, h2o.thick);
    }
    // Ground past ~1600 K glows in the near infrared and red, where air is
    // clear, so no greenhouse holds much more (Boukrouche et al. 2021; the
    // curve is ours): what is over 1500 K closes on 2000. Never colder than its star alone makes it.
    double t = bare * std::pow(1 + 0.75 * tau, 0.25);
    if (t > 1500)
        t = 1500 + (t - 1500) / (1 + (t - 1500) / 500);
    return std::max(t, bare);
}

double mean_surface_k(const World &w)
{
    const double steam = number(w, STEAM, 0);
    return mean_surface_k(physical(w, "star.insolation"), physical(w, "composition.atmosphere_bar") - steam, gas_of(w),
                          surface_gravity(w), steam);
}

double steam_share(const World &w)
{
    const double bar = physical(w, "composition.atmosphere_bar");
    return bar > 0 ? number(w, STEAM, 0) / bar : 0;
}

double vapour_share(const World &w)
{
    const double steam = steam_share(w);
    return steam + (1 - steam) * (gas_of(w).name == std::string("h2o"));
}

double runaway_insolation(const World &w)
{
    const double sea = smooth01(number(w, "composition.water", 0) / 1.0);   // a kilometre covers most of a world
    const double days = std::abs(spin(w).rotation_h) / 24;
    // From a few days' spin to two months' (the paper's slow worlds turn in 60 to 128 days); 1.6 rounded, ours.
    const double slow = smooth01(std::log(std::max(days, 0.01) / 3) / std::log(20.0));
    return (1.8 - 0.5 * sea) * (1 + 0.6 * slow);
}

double clear_tau(const World &w)
{
    const double bar = physical(w, "composition.atmosphere_bar"), steam = number(w, STEAM, 0);
    const Gas &g = gas_of(w);
    // What scatters is the mass overhead: pressure over gravity. A file that
    // names no gas has Earth's column at its pressure, whatever its gravity.
    const double column = *g.name ? EARTH_G / surface_gravity(w) : 1;
    return CLEAR_TAU_PER_BAR * column * ((bar - steam) * g.rayleigh + steam * gas_of("h2o").rayleigh);
}

double lapse_k_per_km(const World &w)
{
    // Earth's 6.5 K/km is 0.66 of its dry g/cp; the same share of any air's.
    return lapse_k_per_km(physical(w, "composition.atmosphere_bar")) * surface_gravity(w) / EARTH_G * EARTH_CP / gas_of(w).cp;
}

double night_ice_km(const World &w) { return number(w, NIGHT_ICE, 0); }

double eddy_size(const World &w)
{
    const double wave = std::sqrt(mean_surface_k(w) / EARTH_MEAN_K * 29 / air_molar_mass(w));
    return std::clamp(wave * std::abs(spin(w).rotation_h) / 24 * 6371 / physical(w, "body.radius_km"), 0.35, 2.5);
}

constexpr double METHANE_SEA_MOST_K = 113;   // its vapour alone is ~1 bar: warmer, a sea is mostly air
constexpr double METHANE_HAZE = 4;   // optical depth a bar (worlds/veiled/titan.toml)

MethaneSea methane_sea(const World &world)
{
    const Gas &ch4 = gas_of("ch4");
    const double km = number(world, "composition.methane", 0), bar = number(world, "composition.atmosphere_bar", 0);
    if (km <= 0 || bar < ch4.triple_bar)
        return {};
    const double boils = condenses_k(ch4, bar);
    if (mean_surface_k(world) >= std::min(boils, METHANE_SEA_MOST_K))
        return {};
    return {km, 273.15 / ch4.triple_k, boils};
}

double brine_freezes_k(double x)
{
    // Through the dilute limit (1.86 K a mole in a kilogram), 25 % at 215.6 K
    // and the eutectic, 176 K; 29.4 % then comes out within 2 K of its table's.
    x = std::clamp(x, 0.0, 0.33);
    return 273.15 - x * (100 + x * (308 + x * 853));
}

double brine_boils_k(double x, double water_boils_k)
{
    if (water_boils_k <= 0)
        return 0;
    // 25 % boils at 310.9 K under 1 atm, and at 20 C water holds 34 %.
    x = std::clamp(x, 0.0, 0.33);
    return water_boils_k - x * (265 - 70 * x);
}

double brine_shift_k(const World &w)
{
    const double x = number(w, "composition.ammonia", 0);
    if (x <= 0 || number(w, "composition.water", 0) <= 0 || methane_sea(w).km > 0)
        return 0;
    return 273.15 - brine_freezes_k(x);
}

World settled(const World &given)
{
    World w = given;
    // Sunlight makes an orange haze of the methane over its seas, Titan's 4 a bar.
    if (methane_sea(w).km > 0)
        w.numbers.emplace("composition.haze", METHANE_HAZE);
    // Under less than its triple point's pressure water is ice or vapour, never a
    // sea. Where the warmest lasting ground is over freezing it has gone: to a
    // locked world's night, as ice, or to space. (Traces, as Mars's, are left be.)
    if (const double sea = number(w, "composition.water", 0); sea > 0.01 && !is_giant(w) && w.numbers.count("body.radius_km") &&
        number(w, "composition.atmosphere_bar", 0) < 0.0061) {
        const double thin = number(w, "composition.atmosphere_bar", 0), mean = mean_surface_k(w);
        const bool locked = spin(w).locked;
        if ((locked ? locked_k(mean, thin, 1) : mean) + brine_shift_k(w) > 273.15) {
            w.numbers["composition.water"] = 0;
            if (locked)
                w.numbers[NIGHT_ICE] = sea;
        }
    }
    const double water = number(w, "composition.water", 0);
    if (w.numbers.count(STEAM) || water <= 0 || !w.numbers.count("body.radius_km") || is_giant(w))
        return w;
    // The same span over which the climate layer fades (climate_weight).
    const double lit = physical(w, "star.insolation") / runaway_insolation(w);
    double up = std::max(smooth01((mean_surface_k(w) + brine_shift_k(w) - 340) / 40), smooth01((lit - 1) / 0.1));
    if (up <= 0)
        return w;
    auto weighs = [&] { return std::min(up * water * 10 * surface_gravity(w), 1000.0); };   // 1 km of water at 9.81 m/s^2 weighs 98 bar
    // What has gone up warms what has not: no sea lasts under that (a runaway).
    if (mean_surface_k(physical(w, "star.insolation"), physical(w, "composition.atmosphere_bar"), gas_of(w), surface_gravity(w), weighs()) > 420)
        up = 1;
    const double steam = weighs();
    w.numbers["composition.water"] = water * (1 - up);
    w.numbers["composition.atmosphere_bar"] = physical(w, "composition.atmosphere_bar") + steam;
    w.numbers[STEAM] = steam;
    return w;
}

std::vector<std::string> doubts(const World &given)
{
    std::vector<std::string> out;
    char line[256];
    auto name = given.texts.find("composition.atmosphere");
    if (name != given.texts.end() && !known_gas(name->second)) {
        std::string all;
        for (const std::string &g : gas_names())
            all += (all.empty() ? "" : ", ") + g;
        out.push_back("`composition.atmosphere` = \"" + name->second + "\" isn't a gas I know (" + all + "): Earth's air is used");
    }
    const World w = settled(given);
    if (!is_rocky(w))
        return out;
    const double bar = physical(w, "composition.atmosphere_bar") - number(w, STEAM, 0);
    const Gas &g = gas_of(w);
    if (w.numbers.count(STEAM)) {
        std::snprintf(line, sizeof line, "too hot for seas: %.0f bar of its water is steam, over ground at %.0f K", w.numbers.at(STEAM),
                      mean_surface_k(w));
        out.push_back(line);
    }
    if (brine_shift_k(w) > 0 && g.oxidises == 2) {
        std::snprintf(line, sizeof line, "ammonia doesn't last under %s: it %s", g.name,
                      g.name == std::string("co2") ? "binds with it and falls out as salt" : "is burnt to nitrogen");
        out.push_back(line);
    }
    if (bar <= 0 || !*g.name)   // no gas named: nothing to doubt
        return out;
    // Air collapses where it is coldest for good: a locked world's night side
    // (nearly as cold as the air is thin), else the mean stands for it.
    const Conditions c = conditions(w);
    const double cold = spin(w).locked ? locked_k(c.mean_k, bar, -1) : c.mean_k;
    const double most = saturation_bar(g, cold);
    if (bar > 1.5 * most) {
        std::snprintf(line, sizeof line, "%.3g bar of %s can't stay up at %.0f K: past %.2g bar it %s", bar, g.name, cold, most,
                      cold < g.triple_k ? "freezes onto the ground" : "rains out");
        out.push_back(line);
    }
    // Escape: the index core/draw.cpp keeps air by, for a gas of nitrogen's
    // weight; a lighter one needs a deeper well.
    const double q = escape_q(surface_gravity(w), physical(w, "body.radius_km"), physical(w, "star.insolation")) *
                     std::min(g.molar_mass / 28, 1.6);
    if (q < 0.03 && bar > 1e-4) {
        std::snprintf(line, sizeof line, "too small and warm to hold %s: %.3g bar of it would escape", g.name, bar);
        out.push_back(line);
    }
    return out;
}

}   // namespace ecumene
