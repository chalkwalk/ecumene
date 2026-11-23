#include "core/derive.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/bake.hpp"
#include "core/glow.hpp"
#include "flow/giant.hpp"
#include "flow/rings.hpp"
#include "rock/rocky.hpp"

namespace ecumene {

namespace {

constexpr double AIRLESS_K = 255;           // at Earth's insolation, with Earth's albedo
constexpr double EARTH_MEAN_K = 288;        // Earth's mean, at 1 bar
constexpr double GREENHOUSE_EXPONENT = 0.9; // infrared depth as bar^0.9 (pressure broadening, less than linear)
constexpr double GIANT_TOP_K = 375;            // a giant's cloud tops at Earth's insolation
constexpr double CLIMATE_WATER_KM = 0.2;       // water over which the climate layer grows in
constexpr double BOIL_FROM_K = 340, BOIL_SPAN_K = 40;
constexpr double ENVELOPE_FROM_KM = 9500;      // ~1.5 Earth radii
constexpr double ENVELOPE_SPAN_KM = 5000;      // to ~2.3
constexpr double CLEAR_TAU_PER_BAR = 0.1;
constexpr double DEEPEST_CRATER_KM = 12;       // at the Moon's gravity; scales as g^0.7
constexpr double MOON_G = 1.62;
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

// Mean temperature at a latitude (rock_surface.comp's, without the lapse rate).
double surface_k_at(double mean_k, double hadley, double sin_lat)
{
    double contrast = 40 * std::clamp(std::sqrt(30 / hadley), 0.5, 1.6);
    return mean_k * (1 + contrast / 288 * (1.0 / 3 - sin_lat * sin_lat));
}

// Ice line: the crust is icy where the airless world is colder than this.
constexpr double ICE_LINE_K = 190, ICE_LINE_SPAN_K = 50;   // Callisto 0.6, Ceres ~0.5, Mars 0
constexpr double ICE_MAX = 0.6;
constexpr double ICE_LOST_TIDAL = 0.6;                      // tidal heating that drives it all out (Io)

}   // namespace

double physical(const World &world, const char *key)
{
    static const std::map<std::string, double> defaults = {
        {"body.age_gyr", 4.5},          {"body.tidal_heating", 0},        {"composition.water", 0},
        {"composition.atmosphere_bar", 0}, {"star.insolation", 1},        {"body.gravity", 1.62},
        {"body.radius_km", 1737}};
    auto d = defaults.find(key);
    return number(world, key, d == defaults.end() ? 0.0 : d->second);
}

std::map<std::string, double> derive_rock_knobs(const World &world)
{
    std::map<std::string, double> k;
    const double t0 = mean_surface_k(physical(world, "star.insolation"), 0);
    const double tidal = physical(world, "body.tidal_heating");
    k["ice"] = world.numbers.count("composition.ice")
                   ? physical(world, "composition.ice")
                   : ICE_MAX * smooth01((ICE_LINE_K - t0) / ICE_LINE_SPAN_K) * (1 - smooth01(tidal / ICE_LOST_TIDAL));
    return k;
}

std::map<std::string, double> derive_giant_knobs(const World &) { return {}; }

double mean_surface_k(double insolation, double atmosphere_bar)
{
    static const double tau_1bar = (std::pow(EARTH_MEAN_K / AIRLESS_K, 4) - 1) / 0.75;
    const double tau = tau_1bar * std::pow(std::max(atmosphere_bar, 0.0), GREENHOUSE_EXPONENT);
    return AIRLESS_K * std::pow(insolation, 0.25) * std::pow(1 + 0.75 * tau, 0.25);
}

double giant_top_k(double insolation)
{
    return std::clamp(GIANT_TOP_K * std::pow(insolation, 0.25), 50.0, 2000.0);
}

double hadley_edge_deg(double rotation_h, double insolation)
{
    return std::clamp(30.0 * std::pow(rotation_h / 24.0, 0.35) * std::pow(insolation, 0.1), 10.0, 85.0);
}

double climate_weight(double water_km, double mean_k)
{
    return smooth01(water_km / CLIMATE_WATER_KM) * (1 - smooth01((mean_k - BOIL_FROM_K) / BOIL_SPAN_K));
}

double lapse_k_per_km(double atmosphere_bar) { return LAPSE_K_KM * smooth01(atmosphere_bar / LAPSE_FULL_BAR); }

double envelope_share(double radius_km) { return smooth01((radius_km - ENVELOPE_FROM_KM) / ENVELOPE_SPAN_KM); }

double crater_transition_km(double gravity) { return 20 * MOON_G / gravity; }

double deepest_crater_km(double gravity) { return DEEPEST_CRATER_KM * std::pow(gravity / MOON_G, 0.7); }

Visibility surface_visibility(const World &world)
{
    Visibility v;
    double bar = number(world, "composition.atmosphere_bar", 0), haze = number(world, "composition.haze", 0);
    v.tau = bar * (CLEAR_TAU_PER_BAR + haze);
    v.envelope = envelope_share(number(world, "body.radius_km", 0));
    v.visible = std::exp(-2 * v.tau) * (1 - v.envelope);
    v.haze_share = v.tau > 0 ? bar * haze / v.tau : 0;
    return v;
}

std::string derive_report(const World &world)
{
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
    add("%-26s %.3f", "hydrogen envelope", vis.envelope);
    if (rocky) {
        add("%-26s %.3g (haze %.0f%%)", "optical depth of the air", vis.tau, 100 * vis.haze_share);
        add("%-26s %.1f%%", "surface seen", 100 * vis.visible);
        if (vis.visible < 0.999)
            add("%-26s %s", "seen through", (giant || vis.envelope > 0) && vis.visible < 0.99 ? "the flow's cloud deck" : "a plain veil");
        const double mean_k = mean_surface_k(insolation, number(world, "composition.atmosphere_bar", 0));
        const double hadley = hadley_edge_deg(number(world, "body.rotation_hours", 24), insolation);
        const double eq = surface_k_at(mean_k, hadley, 0), pole = surface_k_at(mean_k, hadley, 1);
        add("%-26s %.0f K (equator %.0f, poles %.0f)", "mean surface temperature", mean_k, eq, pole);
        if (1.57 * hadley < 85)
            add("%-26s %.1f deg; storm tracks near %.0f deg", "Hadley cell edge", hadley, 1.57 * hadley);
        else
            add("%-26s %.1f deg; no storm tracks", "Hadley cell edge", hadley);
        const double water = number(world, "composition.water", 0);
        add("%-26s %.2f (water %.3g km)", "climate weight", climate_weight(water, mean_k), water);
        add("%-26s %.2f", "heat darkening", smooth01((mean_k - 500) / 500));
        add("%-26s equator %.2f, poles %.2f", "molten", smooth01((eq - 1150) / 300), smooth01((pole - 1150) / 300));
        auto glow = blackbody_glow(eq);
        if (glow[0] > 1e-4)
            add("%-26s %.3g %.3g %.3g (white under the Sun = 1)", "glow at the equator, rgb", glow[0], glow[1],
                glow[2]);
        const double air = number(world, "composition.atmosphere_bar", 0);
        add("%-26s %.2g K a km above the mean surface", "lapse rate", lapse_k_per_km(air));
        const double g = number(world, "body.gravity", 1.6);
        add("%-26s %.0f km; basins relax toward %.1f km deep", "complex craters from", crater_transition_km(g),
            deepest_crater_km(g));
    }
    if (giant) {
        flow::GiantDescription d = giant_description(world);
        flow::GiantOptions o = flow::derive_giant(d);
        auto t = d.values.find("temperature");
        const double top = t == d.values.end() ? 150 : t->second;
        add("%-26s %.0f K%s", "cloud-top temperature", top,
            world.numbers.count("giant.temperature") ? "" : " (from insolation)");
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
    if (number(world, "giant.rings", 0) >= 1) {
        flow::Ring r = flow::make_ring(giant_description(world));
        add("%-26s %.2f to %.2f planet radii (Roche limit %.2f), ice %.2f", "ring", r.inner, r.outer, r.roche,
            r.ice);
    }
    return out;
}

}   // namespace ecumene
