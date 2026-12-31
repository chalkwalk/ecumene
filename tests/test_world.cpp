// World files: reading, checking, and the parameter table they are checked
// against.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include "check.hpp"
#include "core/air.hpp"
#include "core/bake.hpp"
#include "core/conditions.hpp"
#include "core/derive.hpp"
#include "core/draw.hpp"
#include "rock/rocky.hpp"
#include "core/params.hpp"
#include "core/presets.hpp"
#include "core/star.hpp"
#include "core/world.hpp"

using namespace ecumene;

namespace {

bool throws(const std::string &text)
{
    try {
        parse_world(text, "t");
    } catch (const WorldError &) {
        return true;
    }
    return false;
}

void basics()
{
    World w = parse_world("look = 1\nseed = 42\n[body]\nradius_km = 3390\ntidally_locked = true\n", "mars");
    CHECK(w.name == "mars");
    CHECK(w.seed == 42u);
    CHECK(w.numbers.at("body.radius_km") == 3390);
    CHECK(w.flags.at("body.tidally_locked"));
    CHECK(w.warnings.empty());

    CHECK(throws("seed = 1\n"));                         // no look
    CHECK(throws("look = 2\n"));                         // a look this version can't render
    CHECK(throws("look = 1\n[body]\nradius_km = \"big\"\n"));
    CHECK(throws("look = 1\nseed = 1.5\n"));             // integers are whole
    CHECK(throws("look = 1\nname = \"two words\"\n"));
    CHECK(throws("look = = 1\n"));                       // not TOML

    World odd = parse_world("look = 1\ncolour = \"red\"\n[body]\nradius_km = 5\n", "t");
    CHECK(odd.warnings.size() == 2);                      // an unknown key, a value out of range
}

void table()
{
    for (const Param &p : world_params()) {
        CHECK(std::string(p.effect).size() > 10);          // every key says what it does
        if (p.kind == ParamKind::Number || p.kind == ParamKind::Integer)
            CHECK(p.min <= p.max);
        CHECK(find_param(p.key) == &p);                    // no key defined twice
    }
}

void shipped_worlds(const char *dir)
{
    int n = 0;
    for (const auto &e : std::filesystem::recursive_directory_iterator(dir))
        if (e.path().extension() == ".toml") {
            World w = load_world(e.path().string());
            if (!w.warnings.empty())
                std::fprintf(stderr, "%s: %s\n", e.path().string().c_str(), w.warnings[0].c_str());
            CHECK(w.warnings.empty());
            // spin_pinned: no shipped world leaves its spin to the seed (stage 1
            // pinned today's values, so no world changed look when the seed began
            // to draw them).
            const bool pinned = w.numbers.count("body.rotation_hours") && w.numbers.count("body.obliquity_deg") &&
                                w.flags.count("body.tidally_locked");
            if (!pinned)
                std::fprintf(stderr, "%s: spin not pinned\n", e.path().string().c_str());
            CHECK(pinned);
            // real_spin: the real bodies turn as they do.
            const std::string stem = e.path().stem().string();
            if (stem.rfind("mercury", 0) == 0)
                CHECK(spin(w).rotation_h > 1000);   // once in 58.6 days
            if (stem == "r303")
                CHECK(w.numbers.at("body.obliquity_deg") == 3.1);   // the tilt SNIS exported before the pins
            if (stem.rfind("moon", 0) == 0)
                CHECK(spin(w).rotation_h > 600 && !spin(w).locked);   // locked to Earth, not to the Sun
            ++n;
        }
    CHECK(n > 0);
}

// The derived values: Earth's at Earth's keys, and each smooth and within
// its range across the whole space (docs/unified_space.md).
void derived()
{
    auto near = [](double a, double b) { return std::abs(a - b) < 1e-9 * std::max(1.0, std::abs(b)); };
    CHECK(near(mean_surface_k(1, 1), 288));
    CHECK(near(mean_surface_k(1, 0), 255));
    CHECK(std::abs(mean_surface_k(1.91, 92) - 745) < 15);   // Venus
    CHECK(near(hadley_edge_deg(24, 1), 30));
    CHECK(near(climate_weight(2.7, 288), 1));
    CHECK(climate_weight(0, 288) == 0 && climate_weight(2.7, 400) == 0);
    CHECK(envelope_share(6371) == 0 && envelope_share(71492) == 1);
    CHECK(giant_top_k(1e6, 1, 4.5) == 2000 && giant_top_k(1e-9, 1e-6, 13) == 50);
    CHECK(std::abs(giant_top_k(0.0369, 1, 4.5) - 165) < 3);             // Jupiter
    CHECK(std::abs(giant_top_k(0.011, 0.3, 4.55) - 130) < 8);           // Saturn, 134
    CHECK(std::abs(giant_top_k(0.00111, 0.054, 4.5) - 72) < 12);        // Neptune
    double last = 0;
    for (double r = 8000; r <= 16000; r += 50) {   // no jumps across the radius valley
        double e = envelope_share(r);
        CHECK(e >= last && e - last < 0.02);
        last = e;
    }
    World w = parse_world("look = 1\n[body]\nradius_km = 6371\n[composition]\natmosphere_bar = 1\nhaze = 0.1\n", "t");
    Visibility v = surface_visibility(w);
    CHECK(near(v.tau, 0.2) && near(v.haze_share, 0.5) && near(v.visible, std::exp(-0.4)));
    CHECK(derive_report(w).find("surface seen") != std::string::npos);   // a body alone: rocky
}

// The physical description sets the knobs a world file leaves out
// (docs/superpowers/plans/2026-11-22-physics-drives-knobs.md); an explicit key wins.
World physical_world(const std::string &body)
{
    return parse_world("look = 1\n" + body, "t");
}

// Size is no switch: a world's kind follows from its envelope, and that from
// its mass (or, without one, its size and light); the review of 2026-12-24.
void sizes()
{
    auto body = [](double r, double g, const std::string &more = "") {
        return physical_world("[body]\nradius_km = " + std::to_string(r) + "\ngravity = " + std::to_string(g) + "\n" + more);
    };
    // super_earth_stays_rocky, stripped_core_is_bare
    for (double r : {9400.0, 9600.0, 11000.0}) {
        const World w = body(r, 9.81 * r / 6371 * 1.25);
        CHECK(is_rocky(w) && !is_giant(w) && envelope_share(w) < 0.05);
    }
    CHECK(envelope_share(body(11000, 23.07, "[star]\ninsolation = 2000\n")) == 0);
    // puffy_is_gas: Neptune, and a world too light for its size; a brown dwarf's mass doesn't bare it
    CHECK(envelope_share(body(24764, 11.15)) == 1 && envelope_share(body(71492, 24.79 * 12)) == 1);
    CHECK(envelope_share(body(14000, 10)) > 0.6 && is_rocky(body(14000, 10)));
    // the solar system's solid worlds have none
    for (auto [r, g] : {std::pair{6371.0, 9.81}, {6052.0, 8.87}, {3390.0, 3.71}, {2575.0, 1.35}, {252.0, 0.113}})
        CHECK(envelope_share(body(r, g)) == 0);
    // envelope_no_jumps, in size at a fixed density and in gravity at a fixed size
    double last = -1;
    for (double r = 6000; r < 26000; r *= 1.004) {
        const double e = envelope_share(body(r, 2.796e-4 * 3 * r));
        CHECK(last < 0 || std::abs(e - last) < 0.05);
        last = e;
    }
    CHECK(last == 1);
    // envelope_key_wins
    CHECK(envelope_share(body(14000, 10, "[composition]\nenvelope = 0\n")) == 0);
    CHECK(is_giant(body(14000, 10, "[composition]\nenvelope = 1\n")));
    // gravity_from_size: within a tenth or so of the real ones
    auto g_of = [](const std::string &b) { return surface_gravity(physical_world("[body]\n" + b)); };
    CHECK(std::abs(g_of("radius_km = 6371\n") / 9.81 - 1) < 0.02);
    CHECK(std::abs(g_of("radius_km = 3390\n") / 3.71 - 1) < 0.08);
    CHECK(std::abs(g_of("radius_km = 1737\n") / 1.62 - 1) < 0.08);
    CHECK(std::abs(g_of("radius_km = 2410\n[star]\ninsolation = 0.0369\n") / 1.24 - 1) < 0.1);   // Callisto
    CHECK(std::abs(g_of("radius_km = 24764\n[star]\ninsolation = 0.0011\n") / 11.15 - 1) < 0.5);   // its kind spans a factor of a few
    CHECK(std::abs(g_of("radius_km = 71492\n") / 24.79 - 1) < 0.1);
    CHECK(std::abs(g_of("radius_km = 6371\ndensity = 3\n") - 2.796e-4 * 3 * 6371) < 1e-9);
    CHECK(g_of("radius_km = 6371\ndensity = 3\ngravity = 7\n") == 7);
    CHECK(rocky_description(physical_world("[body]\nradius_km = 6371\n")).values.at("gravity") > 9);
    // young_giant_glows: heat from inside, however far its star (HR 8799's
    // planets radiate at ~1000 K); old, it is as cold as its light has it.
    const double young = giant_top_k(0.0005, 5, 0.02), old = giant_top_k(0.0005, 5, 10);
    CHECK(young > 1000 && young < 1600 && old < 250);
}

// Gases are data (core/air.cpp): each warms, scatters, cools with height and
// freezes as measured.
void gases()
{
    auto air = [](const std::string &gas, double bar, double s, double r = 6371, double g = 9.81, double water = 0) {
        char b[320];
        std::snprintf(b, sizeof b, "[body]\nradius_km = %g\ngravity = %g\ntidally_locked = false\nrotation_hours = 24\n[star]\ninsolation = %g\n[composition]\natmosphere_bar = %g\nwater = %g\n",
                      r, g, s, bar, water);
        return physical_world(b + (gas.empty() ? std::string() : "atmosphere = \"" + gas + "\"\n"));
    };
    auto K = [&](const std::string &gas, double bar, double s, double r = 6371, double g = 9.81) { return mean_surface_k(air(gas, bar, s, r, g)); };
    // anchors: Earth, Mars, Venus, Titan; twice the nitrogen +4 to 5 K
    CHECK_NEAR(K("", 1, 1), 288, 1e-9);
    CHECK_NEAR(K("n2", 1, 1), 288, 1);
    CHECK(std::abs(K("co2", 0.006, 0.431, 3390, 3.71) - 208) < 4 && std::abs(K("co2", 92, 1.91, 6052, 8.87) - 740) < 15);
    CHECK(std::abs(K("n2", 1.5, 0.011, 2575, 1.35) - 94) < 4);
    CHECK(K("n2", 2, 1) - 288 > 3 && K("n2", 2, 1) - 288 < 7);
    // co2_warms_more_than_n2; hydrogen_keeps_a_far_world_warm (40 bar, a hundredth of Earth's light)
    CHECK(K("co2", 30, 0.1) > K("n2", 30, 0.1) + 50);
    CHECK(std::abs(K("h2", 40, 0.01, 9500, 17) - 280) < 15);
    // every gas warms more the more of it there is, without a jump at 1 bar
    for (const std::string &g : gas_names()) {
        double last = K(g, 0, 1);
        for (double p = 1e-4; p < 300; p *= 1.05) {
            const double t = K(g, p, 1);
            CHECK(t >= last && t < last * 1.06);
            last = t;
        }
        // saturation_round_trip, at 1 atm: N2 77 K, CO2 195, H2O 373, CH4 112, NH3 240, SO2 263
        CHECK_NEAR(condenses_k(gas_of(g), saturation_bar(gas_of(g), 0.8 * gas_of(g).critical_k)), 0.8 * gas_of(g).critical_k, 0.01);
    }
    for (auto [g, t] : {std::pair{"n2", 77.4}, {"co2", 194.7}, {"h2o", 373.2}, {"ch4", 111.7}, {"nh3", 239.8}, {"so2", 263.1}, {"o2", 90.2}})
        CHECK(std::abs(condenses_k(gas_of(g), 1.013) / t - 1) < 0.02);
    // doubts: air that freezes out, or escapes; none for the real worlds
    CHECK(doubts(air("n2", 0.1, 0.0009)).size() == 1 && doubts(air("co2", 5, 0.05, 6371, 9.81)).size() == 1);
    CHECK(doubts(air("n2", 50, 650, 1000, 1)).size() == 1);
    CHECK(doubts(air("co2", 0.006, 0.431, 3390, 3.71)).empty() && doubts(air("n2", 1.5, 0.011, 2575, 1.35)).empty() &&
          doubts(air("co2", 92, 1.91, 6052, 8.87)).empty() && doubts(air("n2", 1, 1, 6371, 9.81, 2.7)).empty());
    CHECK(doubts(air("methane", 1, 1)).size() == 1);   // unknown_gas_said
    // boiled_seas_are_steam: they join the air, once, and cloud it white
    const World hot = settled(air("n2", 1, 4, 6371, 9.81, 3)), twice = settled(hot);
    CHECK(steam_share(hot) > 0.9 && hot.numbers.at("composition.water") < 0.3 && twice.numbers == hot.numbers);
    CHECK(mean_surface_k(hot) > 1000 && derive_giant_family(hot) == "water" && deck_weight(hot) > 0.9);
    // seas_run_away: past about 1.3 Suns a spinning sea world's go up as steam, all of them; a slow or nearly dry world keeps its longer
    auto sea = [&](double s, double hours, double km) {
        World w = air("n2", 1, s, 6371, 9.81, km);
        w.numbers["body.rotation_hours"] = hours;
        return settled(w);
    };
    CHECK(steam_share(sea(1.2, 24, 3)) == 0 && steam_share(sea(1.5, 24, 3)) > 0.95 && steam_share(sea(1.5, 2000, 3)) == 0);
    CHECK(steam_share(sea(1.6, 24, 0.05)) == 0 && steam_share(sea(2.1, 24, 0.05)) > 0.5);
    for (double s = 1; s < 4; s *= 1.02) {   // no sea under a furnace
        const World w = sea(s, 24, 3);
        CHECK(w.numbers.at("composition.water") == 0 || mean_surface_k(w) < 420);
    }
    // warm_haze_is_the_seeds: a cold giant's haze is as brown as Jupiter's; a warm one's, by its seed
    auto brown = [&](double s, int seed) {
        World w = physical_world("[body]\nradius_km = 70000\ngravity = 24\ntidally_locked = false\n[star]\ninsolation = 1\n");
        w.seed = uint32_t(seed), w.numbers["star.insolation"] = s;
        return giant_description(w).air.organic;
    };
    double least = 1, most_ = 0;
    for (int seed = 1; seed < 40; seed++) {
        CHECK(brown(0.03, seed) == 1);
        least = std::min(least, brown(2, seed)), most_ = std::max(most_, brown(2, seed));
    }
    CHECK(least >= 0 && least < 0.1 && most_ > 0.7 && most_ <= 1);
    // steam_clouds_by_night: a locked world's day side clears; one that turns has no lasting day side
    World still = air("n2", 1, 3, 6371, 9.81, 3);
    CHECK(derive_giant_knobs(settled(still)).count("day_night") == 0);
    still.flags["body.tidally_locked"] = true;
    CHECK(derive_giant_knobs(settled(still)).at("day_night") > 0.9);
    // greenhouse_has_a_ceiling: hot steam's ground melts, and stops there
    CHECK(mean_surface_k(settled(air("co2", 1.7, 300, 14078, 37.9, 2.1))) < 2000 && mean_surface_k(air("h2o", 900, 10)) > 1500);
    CHECK(settled(air("n2", 1, 1, 6371, 9.81, 3)).numbers.count("air.steam_bar") == 0);
}

// One temperature field for a locked world, whatever its air (locked_k), and
// its weather's size (eddy_size).
void locked_and_eddies()
{
    // airless: each place its own sun's heat, a dead night; thick air evens it out
    CHECK(locked_k(300, 0, 1) > 440 && locked_k(300, 0, 1) < 480 && locked_k(300, 0, -1) < 50);
    CHECK(locked_k(300, 1, 1) - locked_k(300, 1, -1) < 0.5 * (locked_k(300, 0, 1) - locked_k(300, 0, -1)));
    // colder toward midnight at any pressure, and no jump anywhere in pressure or mean
    for (double bar : {0.0, 0.001, 0.02, 0.1, 1.0, 50.0})
        for (double t : {40.0, 200.0, 288.0, 450.0, 2000.0})
            for (double mu = -1; mu < 0.995; mu += 0.01) {
                CHECK(locked_k(t, bar, mu + 0.01) >= locked_k(t, bar, mu) - 1e-9 && locked_k(t, bar, mu) > 0);
                CHECK(std::abs(locked_k(t, bar * 1.02, mu) - locked_k(t, bar, mu)) < 0.02 * t);
                CHECK(std::abs(locked_k(t * 1.01, bar, mu) / locked_k(t, bar, mu) - 1) < 0.05);
            }
    auto size = [](double r, double hours) {
        char b[200];
        std::snprintf(b, sizeof b, "[body]\nradius_km = %g\ngravity = 9.81\ntidally_locked = false\nrotation_hours = %g\n[star]\ninsolation = 1\n[composition]\natmosphere_bar = 1\n", r, hours);
        return eddy_size(physical_world(b));
    };
    CHECK_NEAR(size(6371, 24), 1, 0.01);
    CHECK_NEAR(size(12742, 24), 0.5, 0.01);   // bigger world, smaller weather on it
    // lock_by_year: hot Jupiters and M dwarfs' close worlds, not Earth, Mercury seldom, nothing far out
    CHECK(lock_chance(3, true) == 1 && lock_chance(12, false) == 0.9 && lock_chance(365, false) == 0 && lock_chance(60, true) == 0);
    CHECK(lock_chance(88, false) > 0.05 && lock_chance(88, false) < 0.5);
    CHECK(size(6371, 12) < 0.55 && size(6371, 5000) == 2.5);
}

void life_and_warnings()
{
    auto L = [](const std::string &b) { return life(physical_world(b)); };
    CHECK(L("[body]\nage_gyr = 0.3\n") == 0 && L("[body]\nage_gyr = 4.5\n") == 1 && L("") == 1);
    CHECK(L("[history]\nlife = 0\n") == 0);
    CHECK(rocky_description(physical_world("[body]\nradius_km = 6371\n[history]\nlife = 0.4\n")).values.at("life") == 0.4);
    // unused_key_warns: a key nothing reads says so
    CHECK(physical_world("[body]\nyear_days = 300\n").warnings.empty());
    for (const Param &p : world_params())
        if (!p.in_use && p.kind == ParamKind::Text)
            CHECK(!parse_world(std::string("look = 1\n") + p.key + " = \"x\"\n", "t").warnings.empty());
}

void knobs()
{
    // grey_stays_empty
    World grey = physical_world("");
    CHECK(!is_rocky(grey) && !is_giant(grey));
    // physical_only_is_rocky
    World mars = physical_world("[body]\nradius_km = 3390\n");
    CHECK(is_rocky(mars) && !is_giant(mars));
    World big = physical_world("[body]\nradius_km = 71492\n");
    CHECK(is_giant(big) && !is_rocky(big));
    // explicit_rock_key_wins
    const std::string callisto = "[body]\nradius_km = 2410\ngravity = 1.24\n[star]\ninsolation = 0.0369\n";
    CHECK(std::abs(rocky_description(physical_world(callisto)).values.at("ice") - 0.6) < 0.05);
    CHECK(rocky_description(physical_world(callisto + "[rock]\nice = 0.1\n")).values.at("ice") == 0.1);
    CHECK(derive_report(physical_world(callisto)).find("rock.ice") != std::string::npos);
}

std::map<std::string, double> K(const std::string &body) { return derive_rock_knobs(physical_world(body)); }

const std::string MOON = "[body]\nradius_km = 1737\ngravity = 1.62\n[star]\ninsolation = 1\n";
const std::string EARTH = "[body]\nradius_km = 6371\ngravity = 9.81\n[star]\ninsolation = 1\n"
                          "[composition]\natmosphere_bar = 1\nwater = 2.7\n";
const std::string VENUS = "[body]\nradius_km = 6052\ngravity = 8.87\n[star]\ninsolation = 1.91\n"
                          "[composition]\natmosphere_bar = 92\n";
const std::string IO = "[body]\nradius_km = 1822\ngravity = 1.8\ntidal_heating = 1\n[star]\ninsolation = 0.0369\n";

// Heat and age: craters, lava, tectonics.
void heat_and_age()
{
    auto moon = K(MOON);   // moon_like
    CHECK(moon.at("craters") > 0.85);
    CHECK(moon.at("volcanism") >= 0.05 && moon.at("volcanism") <= 0.25);
    CHECK(std::abs(moon.at("degradation") - 0.6) < 0.05);
    auto earth = K(EARTH);   // earth_like
    // Craters come from the flux by surface age now: plates and resurfacing
    // set the surface's age, not the count's multiplier.
    CHECK(earth.at("continents") > 0.9 && earth.at("craters") == 1);
    auto venus = K(VENUS);   // venus_like
    CHECK(venus.at("surface_age_gyr") >= 0.3 && venus.at("surface_age_gyr") <= 0.8);
    CHECK(venus.at("volcanism") > 0.4 && venus.at("continents") < 0.1 && venus.at("shields") >= 3);
    auto io = K(IO);   // io_like
    CHECK(io.at("surface_age_gyr") < 0.05 && io.at("volcanism") + io.at("sulfur") > 0.4 && io.at("ice") == 0);   // lava, or sulfur over it (step 4)
    // older_more_craters, tidal_resurfaces
    CHECK(K("[body]\nradius_km = 1737\ngravity = 1.62\nage_gyr = 1\n").at("surface_age_gyr") < moon.at("surface_age_gyr"));
    CHECK(K("[body]\nradius_km = 1737\ngravity = 1.62\ntidal_heating = 1\n").at("surface_age_gyr") <
          moon.at("surface_age_gyr"));
    // explicit_history_key_wins
    CHECK(K(EARTH + "[history]\ntectonics = 0\n").at("continents") == 0);
    // plates_bar_a_tharsis: a lid that moves carries a plume's volcanoes
    // away as a chain, so no one bulge grows; set or derived, plates of any
    // strength leave no giant shields (the catalogue desert grew one).
    const std::string DESERT = "[body]\nradius_km = 5900\ngravity = 8.6\n[star]\ninsolation = 1.35\n"
                               "[composition]\natmosphere_bar = 0.75\nwater = 0.08\n";
    CHECK(rocky_description(physical_world(DESERT + "[rock]\ncontinents = 0.35\n")).values.at("shields") == 0);
    CHECK(K(DESERT + "[history]\ntectonics = 0.35\n").at("shields") == 0);
    // ...nor one canyon system cracked off a bulge: its rifts are where its plates part.
    CHECK(K(DESERT + "[history]\ntectonics = 0.35\n").at("rift") == 0);
    // continents_past_one: the key runs to 1.5; what follows from it stays in range.
    {
        auto big = K(DESERT + "[rock]\ncontinents = 1.4\n");
        CHECK(big.at("craters") >= 0 && big.at("volcanism") >= 0 && big.at("rift") >= 0);
    }
}

const std::string MARS = "[body]\nradius_km = 3390\ngravity = 3.71\n[star]\ninsolation = 0.431\n"
                         "[composition]\natmosphere_bar = 0.006\natmosphere = \"co2\"\n";

// A world from numbers alone, for the sweeps.
World swept(double r, double g, double s, double p, double w, double a, double h)
{
    char buf[512];
    std::snprintf(buf, sizeof buf,
                  "look = 1\n[body]\nradius_km = %.9g\ngravity = %.9g\nage_gyr = %.9g\ntidal_heating = %.9g\n"
                  "[star]\ninsolation = %.9g\n[composition]\natmosphere_bar = %.9g\nwater = %.9g\n"
                  "atmosphere = \"co2\"\n",
                  r, g, a, h, s, p, w);
    return parse_world(buf, "t");
}

const rock::RockParam &rock_param(const std::string &key)
{
    for (const rock::RockParam &p : rock::rock_params())
        if (key == p.key)
            return p;
    throw std::out_of_range(key);
}

// Giants' weather from heat and light.
void giants()
{
    const std::string jupiter = "[body]\nradius_km = 71492\ngravity = 24.79\n[star]\ninsolation = 0.0369\n";
    auto G = [](const std::string &body) { return derive_giant_knobs(physical_world(body)); };
    // hot_giants_have_no_ice_cloud
    CHECK_NEAR(G("[body]\nradius_km = 71492\ngravity = 24.79\n[star]\ninsolation = 0.037\n").at("cirrus"), 0.3, 1e-9);
    CHECK(G("[body]\nradius_km = 71492\ngravity = 24.79\n[star]\ninsolation = 40\n").at("cirrus") == 0);
    auto j = G(jupiter);   // jupiter_like
    CHECK(j.at("turbulence") >= 0.7 && j.at("turbulence") <= 0.85);
    CHECK(j.at("activity") >= 0.4 && j.at("activity") <= 0.6);
    {
        // giants_differ_by_seed: the same planet's weather varies, its physics doesn't
        const std::string body = "[body]\nradius_km = 71492\ngravity = 24.79\n[star]\ninsolation = 0.037\n";
        std::set<double> contrast, storms;
        for (int seed = 1; seed <= 40; seed++) {
            const auto k = derive_giant_knobs(physical_world("seed = " + std::to_string(seed) + "\n" + body));
            contrast.insert(k.at("band_contrast")), storms.insert(k.at("storms"));
            CHECK(k.at("equator") > 0 && k.at("band_contrast") > 0.5);
        }
        CHECK(contrast.size() > 35 && storms.size() == 4);
        // ice_giants_blow_west, as Uranus and Neptune do; and faintly banded
        const auto n = G("[body]\nradius_km = 24764\ngravity = 11.15\n[star]\ninsolation = 0.00111\n");
        CHECK(n.at("equator") < 0 && n.at("band_contrast") < 0.45);
    }
    {
        // only_locked_giants_have_a_night_side, and hotter ones a deeper one
        const std::string body = "[body]\nradius_km = 90000\ngravity = 15\ntidally_locked = ";
        const auto at = [&](const char *locked, const char *light) {
            const auto k = G(body + locked + "\n[star]\ninsolation = " + light + "\n");
            return k.count("day_night") ? k.at("day_night") : 0.0;
        };
        CHECK(at("false", "1000") == 0);
        CHECK(at("true", "40") >= 0.25 && at("true", "2000") > at("true", "300") && at("true", "300") > at("true", "40"));
    }
    // cold_light_giant_hazier
    auto saturn = G("[body]\nradius_km = 60268\ngravity = 10.44\n[star]\ninsolation = 0.011\n");
    auto hot = G("[body]\nradius_km = 71492\ngravity = 24.79\n[giant]\ntemperature = 1650\n");
    CHECK(saturn.at("haze") > j.at("haze") && j.at("haze") >= hot.at("haze"));
    // young_giant_more_active
    CHECK(G("[body]\nradius_km = 71492\ngravity = 24.79\nage_gyr = 0.5\n[star]\ninsolation = 0.0369\n").at("activity") >
          j.at("activity"));
    // explicit_giant_key_wins, no_derive_keeps_defaults
    World w = physical_world(jupiter + "[giant]\nturbulence = 0.3\n");
    CHECK(giant_description(w).values.at("turbulence") == 0.3);
    CHECK(giant_description(physical_world(jupiter), false).values.count("turbulence") == 0);
}

// Ices, air and water.
void ice_air_water()
{
    auto mars = K(MARS);   // mars_like
    CHECK(mars.at("dust") > 0.6 && mars.at("rust") > 0.6);
    CHECK(mars.at("caps") >= 60 && mars.at("caps") <= 88);
    CHECK(mars.at("rift") > 0.5 && mars.at("valleys") > 0.3 && mars.at("dust_storms") >= 1);
    auto callisto = K("[body]\nradius_km = 2410\ngravity = 1.24\n[star]\ninsolation = 0.0369\n");
    CHECK(callisto.at("ice") >= 0.4 && callisto.at("ice") <= 0.7);
    CHECK(callisto.at("volcanism") < 0.02 && callisto.at("dust") == 0);
    std::string ch4 = MARS;   // reducing_air_no_rust
    ch4.replace(ch4.find("co2"), 3, "ch4");
    CHECK(K(ch4).at("rust") == 0);
    {
        // air_that_stands: a drawn world's air never lies frozen by its own count
        int frozen = 0;
        for (uint32_t seed = 0; seed < 400; seed++)
            for (const std::string &m : doubts(settled(parse_world(draw_world(seed).text, "x"))))
                frozen += m.find("can't stay up") != std::string::npos;
        CHECK(frozen == 0);
        // ice_by_weight: as cold and as big, a light world is icy and a heavy one rock; Io is pale with sulfur
        const auto cold_moon = [](const char *g, const char *tides) {
            return K(std::string("[body]\nradius_km = 1800\ngravity = ") + g + "\ntidal_heating = " + tides + "\n[star]\ninsolation = 0.037\n");
        };
        CHECK(cold_moon("0.9", "0").at("ice") > 0.5 && cold_moon("1.45", "0").at("ice") > 0.5 && cold_moon("1.8", "0").at("ice") < 0.02);
        CHECK(cold_moon("1.8", "1").at("albedo") > 0.5 && cold_moon("1.8", "0").at("albedo") < 0.2);
        // no_seas_in_a_vacuum: a hot airless world's water goes to a locked one's night, or to space
        const auto bare = [](const char *locked, const char *light) {
            return settled(parse_world(std::string("look = 1\n[body]\nradius_km = 2900\ngravity = 3.5\ntidally_locked = ") + locked +
                                       "\n[star]\ninsolation = " + light + "\n[composition]\natmosphere_bar = 0\nwater = 0.05\n", "x"));
        };
        CHECK(bare("true", "1.5").numbers.at("composition.water") == 0 && night_ice_km(bare("true", "1.5")) == 0.05);
        CHECK(derive_rock_knobs(bare("true", "1.5")).at("caps") > 0);
        CHECK(bare("false", "3").numbers.at("composition.water") == 0 && night_ice_km(bare("false", "3")) == 0);
        CHECK(bare("false", "0.04").numbers.at("composition.water") == 0.05);   // ice, and it stays
        // caps_of_the_air's_own_frost: nitrogen at 38 K lies on the poles; bare ice as cold has nothing to move
        const auto cold = [](const char *bar) {
            return K(std::string("[body]\nradius_km = 1200\ngravity = 0.62\ntidally_locked = false\n[star]\ninsolation = 0.00066\n"
                                 "[composition]\natmosphere = \"n2\"\natmosphere_bar = ") + bar + "\n").at("caps");
        };
        CHECK(cold("0.00001") > 0 && cold("0") == 0);
    }
    {
        // hot_skies_are_clear: steam clouds over at 2.6 Suns, and can't at 50; nor can acid
        const auto sky = [](const char *light, const char *water) {
            return deck_weight(settled(parse_world(std::string("look = 1\n[body]\nradius_km = 6400\ngravity = 9.8\n[star]\ninsolation = ") + light +
                                                   "\n[composition]\natmosphere = \"co2\"\natmosphere_bar = 90\nwater = " + water + "\n", "x")));
        };
        CHECK(sky("2.6", "1") > 0.9 && sky("50", "1") == 0 && sky("1.9", "0") > 0.9 && sky("50", "0") == 0);
        // nitrogen_clouds_are_water: a deep dry nitrogen sky has no deck, a wet one water's, never ammonia
        const auto deep = [](const char *gas, const char *water) {
            return physical_world(std::string("[body]\nradius_km = 7000\ngravity = 11\n[star]\ninsolation = 0.3\n[composition]\natmosphere_bar = 60\n"
                                              "atmosphere = \"") + gas + "\"\nwater = " + water + "\n");
        };
        CHECK(deck_weight(deep("n2", "0")) == 0 && derive_giant_family(deep("n2", "0")).empty());
        CHECK(deck_weight(deep("n2", "2")) > 0.5 && derive_giant_family(deep("n2", "2")) == "water");
        CHECK(deck_weight(deep("h2", "0")) > 0.1);
    }
    {
        // methane_seas_where_methane_is_liquid, and its rivers wear the ground
        const auto of = [](const char *light, const char *bar) {
            return physical_world(std::string("[body]\nradius_km = 2575\ngravity = 1.35\n[star]\ninsolation = ") + light +
                                  "\n[composition]\natmosphere = \"n2\"\nmethane = 0.2\natmosphere_bar = " + bar + "\n");
        };
        const World cold = of("0.011", "1.5");
        CHECK(methane_sea(cold).km == 0.2 && methane_sea(of("1", "1.5")).km == 0 && methane_sea(of("0.011", "0.01")).km == 0);
        CHECK(methane_sea(of("0.011", "20")).km == 0);   // liquid under 20 bar, but too warm to stay a sea
        const auto d = rocky_description(cold).values;
        CHECK(d.at("mean_k") > 262 && d.at("mean_k") < d.at("boiling_k") && d.at("life") == 0 && d.at("water_km") == 0.2);
        CHECK(derive_rock_knobs(cold).at("erosion") > 0.3 && derive_rock_knobs(cold).at("organics") == 1);
        // an orange haze of its own, unless the file gives one
        World clear = cold;
        clear.numbers["composition.haze"] = 0;
        CHECK(settled(cold).numbers.at("composition.haze") == 4 && settled(clear).numbers.at("composition.haze") == 0);
        std::fprintf(stderr, "methane: %.0f of water's degrees, boils at %.0f\n", d.at("mean_k"), d.at("boiling_k"));
    }
    {
        // ammonia_keeps_seas_liquid: published points, and a cold world with a sea only by it
        CHECK_NEAR(brine_freezes_k(0), 273.15, 1e-9);
        CHECK_NEAR(brine_freezes_k(0.25), 215.6, 1.0);
        CHECK_NEAR(brine_freezes_k(0.294), 193.7, 2.5);
        CHECK_NEAR(brine_freezes_k(0.33), 176, 1.0);
        CHECK_NEAR(brine_boils_k(0.25, 373.15), 310.9, 1.0);
        const auto of = [](const std::string &rest) {
            return physical_world("[body]\nradius_km = 5200\ngravity = 6\n[star]\ninsolation = 0.4\n[composition]\natmosphere_bar = 1.5\n" + rest + "\n");
        };
        const World plain = of("atmosphere = \"n2\"\nwater = 1.2"), brine = of("atmosphere = \"n2\"\nwater = 1.2\nammonia = 0.25");
        const auto p = rocky_description(plain).values, d = rocky_description(brine).values;
        CHECK(p.at("mean_k") < 245 && !p.count("ammonia"));
        CHECK(d.at("mean_k") > 275 && d.at("mean_k") < 300 && d.at("life") == 0 && d.at("water_km") == 1.2);
        CHECK(d.at("boiling_k") > d.at("mean_k") + 60 && d.at("daily_swing_k") == p.at("daily_swing_k"));
        CHECK(brine_shift_k(of("atmosphere = \"n2\"\nammonia = 0.25")) == 0);   // dry: nothing to keep liquid
        CHECK(doubts(brine).empty());
        CHECK(doubts(of("atmosphere = \"co2\"\nwater = 1.2\nammonia = 0.25")).size() == 1);
        std::fprintf(stderr, "ammonia: %.0f of water's degrees, boils at %.0f\n", d.at("mean_k"), d.at("boiling_k"));
    }
    {
        // colour_follows_the_ground: no iron no rust, too cold no rust, organics under a cold methane air
        const std::string at = "[body]\nradius_km = 3390\ngravity = 3.71\n[star]\ninsolation = ";
        const auto of = [&](const std::string &light, const std::string &comp) {
            return K(at + light + "\n[composition]\natmosphere_bar = 0.05\n" + comp + "\n");
        };
        CHECK(of("0.43", "atmosphere = \"co2\"\ncrust_iron = 1").at("rust") < 0.15 * of("0.43", "atmosphere = \"co2\"\ncrust_iron = 18").at("rust"));
        CHECK(of("0.001", "atmosphere = \"co2\"").at("rust") == 0);
        CHECK(of("0.01", "atmosphere = \"ch4\"").at("organics") > 0.5 && of("0.43", "atmosphere = \"co2\"").at("organics") == 0);
        CHECK_NEAR(of("1", "crust_iron = 8").at("iron"), 0.2, 1e-9);
    }
    auto earth = K(EARTH);   // wet_world_no_caps
    CHECK(earth.at("caps") == 0 && earth.at("dust") < 0.05 && earth.at("erosion") > 0.9);

    // knobs_in_range: the whole space
    int bad = 0;
    for (double r : {200.0, 1000.0, 3000.0, 6371.0, 9000.0})
        for (double s : {1e-4, 0.01, 0.4, 1.0, 30.0, 5000.0})
            for (double p : {0.0, 0.001, 0.01, 1.0, 90.0})
                for (double w : {0.0, 0.1, 3.0})
                    for (double a : {0.01, 4.5, 13.0})
                        for (double h : {0.0, 1.0})
                            for (const auto &[key, v] : derive_rock_knobs(swept(r, 9.81 * r / 6371, s, p, w, a, h))) {
                                const rock::RockParam &q = rock_param(key);
                                if (!std::isfinite(v) || v < q.wild_low || v > q.wild_high) {
                                    if (++bad < 5)
                                        std::fprintf(stderr, "%s = %g outside %g to %g (r %g s %g p %g w %g a %g h %g)\n",
                                                     key.c_str(), v, q.wild_low, q.wild_high, r, s, p, w, a, h);
                                }
                            }
    CHECK(bad == 0);

    // knobs_smooth: along each axis from Mars, 1% steps
    const double base[7] = {3390, 3.71, 0.431, 0.006, 0.01, 4.5, 0.01};
    for (int axis : {0, 2, 3, 4, 5, 6}) {
        double v[7];
        std::copy(base, base + 7, v);
        std::map<std::string, double> last;
        for (int i = 0; i < 200; i++) {
            if (axis == 0)
                v[1] = 3.71 * v[0] / 3390;
            auto now = derive_rock_knobs(swept(v[0], v[1], v[2], v[3], v[4], v[5], v[6]));
            if (now.at("caps") == 0)
                now["caps"] = 90;   // no cap is a cap at the pole: same extent, other encoding
            for (const auto &[key, x] : now) {
                const rock::RockParam &q = rock_param(key);
                if (!last.empty() && !q.integer && std::abs(x - last[key]) > 0.1 * (q.wild_high - q.wild_low)) {
                    std::fprintf(stderr, "%s jumps %g to %g along axis %d\n", key.c_str(), last[key], x, axis);
                    CHECK(false);
                }
            }
            last = now;
            v[axis] *= 1.01;
            if (axis == 0)
                v[1] = 3.71 * v[0] / 3390;
        }
    }
}

// Conditioned processes (step 4): what only hand-written worlds reached.
void processes(const std::string &dir)
{
    World venus = physical_world(VENUS + "atmosphere = \"co2\"\n");
    CHECK(deck_weight(venus) > 0.95);   // venus_deck
    CHECK(derive_giant_family(venus) == "sulfuric");
    CHECK(std::abs(derive_giant_knobs(venus).at("temperature") - 231) < 10);
    CHECK(deck_weight(physical_world(EARTH)) == 0);   // earth_no_deck
    CHECK(deck_weight(physical_world("[body]\nradius_km = 2575\ngravity = 1.35\n[star]\ninsolation = 0.011\n"
                                     "[composition]\natmosphere_bar = 1.5\nhaze = 4\n")) == 0);   // titan_no_deck
    double last = 0;   // deck_fades_in
    for (double bar = 1; bar <= 100; bar *= 1.01) {
        char buf[200];
        std::snprintf(buf, sizeof buf, "[body]\nradius_km = 6052\ngravity = 8.87\n[star]\ninsolation = 1.91\n"
                                       "[composition]\natmosphere_bar = %.9g\n", bar);
        const double w = deck_weight(physical_world(buf));
        CHECK(w >= last - 1e-12 && w - last < 0.05);
        if (bar == 1)
            CHECK(w == 0);
        last = w;
    }

    // Tides: sulfur and calderas (io_like, europa_no_sulfur)
    const std::string EUROPA = "[body]\nradius_km = 1561\ngravity = 1.31\ntidal_heating = 0.3\n[star]\ninsolation = 0.0369\n";
    auto io = K(IO), europa = K(EUROPA), moon = K(MOON);
    CHECK(io.at("sulfur") > 0.9 && io.at("paterae") >= 350 && io.at("paterae") <= 500 && io.at("volcanism") < 0.2);
    CHECK(europa.at("sulfur") < 0.05 && moon.at("paterae") == 0);
    // An ice shell: lineae and chaos (europa_like, enceladus_like, io_not_shelled)
    CHECK(europa.at("lineae") >= 300 && europa.at("lineae") <= 500 && europa.at("chaos") > 0.3);
    auto enceladus = K("[body]\nradius_km = 252\ngravity = 0.113\ntidal_heating = 0.3\n[star]\ninsolation = 0.011\n");
    CHECK(enceladus.at("lineae") >= 80 && enceladus.at("lineae") <= 220);
    CHECK(io.at("lineae") == 0);
    auto callisto = K("[body]\nradius_km = 2410\ngravity = 1.24\n[star]\ninsolation = 0.0369\n");
    CHECK(callisto.at("lineae") == 0);
    // The cold: nitrogen and tholins (pluto_like)
    auto pluto = K("[body]\nradius_km = 1188\ngravity = 0.62\n[star]\ninsolation = 0.000642\n"
                   "[composition]\natmosphere_bar = 1e-5\n");
    CHECK(pluto.at("nitrogen") >= 0.03 && pluto.at("nitrogen") <= 0.05 && pluto.at("tholins") > 0.6);
    CHECK(callisto.at("nitrogen") < 0.005 && callisto.at("tholins") == 0);
    // plains_by_iron: lava is as dark as its iron makes it (Mercury's ~2 % FeO
    // plains barely differ from its highlands; the Moon's maria do).
    auto mercury = K("[body]\nradius_km = 2440\ngravity = 3.7\n[star]\ninsolation = 6.67\n");
    CHECK(mercury.at("mare_dark") > 0.14 && mercury.at("mare_dark") < 0.2 && moon.at("mare_dark") > 0.5);
    // ice_brightness: a young shell is fresh frost (Europa 0.67, Enceladus ~0.8
    // Bond), cold old ice middling (Rhea, Pluto), warm old ice under its own dark lag (Callisto ~0.2).
    CHECK(derive_rock_knobs(load_world(dir + "/twins/europa_twin.toml")).at("albedo") > 0.5);
    CHECK(derive_rock_knobs(load_world(dir + "/twins/enceladus_twin.toml")).at("albedo") > 0.5);
    CHECK(callisto.at("albedo") < 0.22 && pluto.at("albedo") > 0.28);
    // Evaporite flats (step 5): a dry world whose air once ran water
    auto dry_mars = K(MARS);
    CHECK(dry_mars.at("salt") > 0.3);
    // dust_takes_time: grinding rock to dust, rusting it and leaving a sea's
    // salt take ages; a volcanic world 50 Myr old shows its rock.
    std::string born = MARS;
    born.insert(born.find("radius_km"), "age_gyr = 0.05\n");
    auto newborn = K(born);
    CHECK(newborn.at("dust") < 0.25 * dry_mars.at("dust") && newborn.at("salt") < 0.25 * dry_mars.at("salt"));
    CHECK(dry_mars.at("dust") > 0.85);
    CHECK(K(EARTH).at("salt") == 0 && moon.at("salt") == 0);   // salt_none_wet, salt_none_airless
}

// Drawn worlds: physical keys only, from a seed, coherent.
void draws()
{
    CHECK(draw_world(7).text == draw_world(7).text);   // draw_same_seed_same_text
    CHECK(draw_world(7).text != draw_world(8).text);
    std::map<DrawClass, int> count;
    int brines = 0;
    int forced = 0, needs_air = 0, bare = 0, partly = 0, full = 0, between = 0, ringed = 0;
    auto num = [](const World &w, const char *k, double d) {
        auto it = w.numbers.find(k);
        return it == w.numbers.end() ? d : it->second;
    };
    std::vector<uint32_t> seeds = {0u, 4294967295u};
    for (uint32_t s = 1; s <= 2000; s++)
        seeds.push_back(s);
    for (uint32_t seed : seeds) {
        Drawn d = draw_world(seed);
        World w = parse_world(d.text, "d");
        if (!w.warnings.empty()) {   // draw_parses_clean
            std::fprintf(stderr, "draw %u: %s\n", seed, w.warnings[0].c_str());
            CHECK(false);
        }
        CHECK(d.text.find("rock.") == std::string::npos && d.text.find("[rock]") == std::string::npos);
        CHECK(d.text.find("tidally_locked = ") != std::string::npos);   // draw_sets_lock
        CHECK(d.text.find("[giant]") == std::string::npos && d.text.find("[history]") == std::string::npos);
        if (seed >= 1)
            count[d.cls]++;
        // draw_kinds
        if (d.cls == DrawClass::Giant)
            CHECK(is_giant(w));
        else if (d.cls == DrawClass::Midsize) {   // draw_midsize: bare, veiled in hydrogen, or a small giant
            const double e = envelope_share(w), r = num(w, "body.radius_km", 0);
            CHECK(r > 7000 && r < 32000);
            bare += e < 0.01, partly += e >= 0.01 && e < 1, full += e >= 1;
            between += r > 9000 && r < 25000;
            CHECK(is_giant(w) == (e >= 1));
        } else
            CHECK(is_rocky(w) && !is_giant(w));
        ringed += num(w, "body.ring", 0) > 0 && d.cls == DrawClass::Giant;
        const double S = num(w, "star.insolation", 1), P = num(w, "composition.atmosphere_bar", 0);
        const double g = num(w, "body.gravity", 0), R = num(w, "body.radius_km", 0);
        const double q = 2 * g * R / 1000 / mean_surface_k(S, 0);
        // draw_air_kept_by_escape
        if (d.cls == DrawClass::Dusty || d.cls == DrawClass::Wet || d.cls == DrawClass::Veiled) {
            needs_air++;
            CHECK(P > 0);
            if (q <= 0.06)
                forced++;
        } else if (d.cls != DrawClass::Giant && d.cls != DrawClass::Midsize && P > 0) {
            CHECK(q > 0.005);
        }
        if (d.cls == DrawClass::Wet) {   // draw_wet_is_temperate
            const double shift = brine_shift_k(w), t = mean_surface_k(w) + shift;   // under its own gas; in water's degrees
            CHECK(t >= 260 && t <= 330);
            brines += shift > 0;
            CHECK(shift == 0 || (doubts(w).empty() && num(w, "composition.ammonia", 0) >= 0.08));
        }
        if (d.cls == DrawClass::Icy)   // draw_icy_is_cold
            CHECK(mean_surface_k(S, 0) < 190);
    }
    CHECK(forced * 20 < needs_air);
    std::fprintf(stderr, "draw: %d wet worlds with ammonia\n", brines);
    CHECK(brines > count[DrawClass::Wet] / 12 && brines < count[DrawClass::Wet] / 4);
    for (const auto &[cls, n] : count) {   // draw_classes_balanced
        std::fprintf(stderr, "draw: %s %d\n", class_name(cls), n);
        CHECK(n >= 180 && n <= 340);
    }
    std::fprintf(stderr, "draw: mid-size %d bare, %d partly enveloped, %d all gas, %d of 9000 to 25000 km; %d giants ringed\n", bare,
                 partly, full, between, ringed);
    CHECK(bare > 40 && partly > 30 && full > 40 && between > 150 && ringed > 40);
    CHECK(count.size() == 8);
}

void stars()
{
    // kepler_year: a year from the star and the light received.
    auto year = [](const char *body) { return year_days(parse_world(std::string("look = 1\n") + body, "y")); };
    CHECK(std::abs(year("[star]\nspectral_type = \"G2\"\ninsolation = 1\n") - 365.25) < 15);
    CHECK(std::abs(year("[star]\nspectral_type = \"G2\"\ninsolation = 0.431\n") - 687) < 40);   // Mars
    CHECK(std::abs(year("[star]\nspectral_type = \"G2\"\ninsolation = 6.67\n") - 88) < 6);      // Mercury
    CHECK(std::abs(year("[star]\ninsolation = 1\n") - 365.25) < 15);                           // no type: the Sun
    CHECK(year("[star]\nspectral_type = \"M5\"\ninsolation = 1\n") < 30);                        // close in, dim star
    CHECK(year("[body]\nyear_days = 1000\n") == 1000);                                         // set wins
    for (const char *t : {"O5", "A0", "F5", "K5", "M9", "L5", "T5", "DA2"})                    // star_edges
        for (double s : {1e-4, 1.0, 5000.0}) {
            char b[96];
            std::snprintf(b, sizeof b, "[star]\nspectral_type = \"%s\"\ninsolation = %g\n", t, s);
            const double y = year(b);
            CHECK(std::isfinite(y) && y > 0);
        }
}

void spins()
{
    const std::string BARE = "look = 1\nseed = %u\n[body]\nradius_km = 6000\ngravity = 9\n[star]\nspectral_type = \"G2\"\ninsolation = 1\n";
    auto at = [&](uint32_t seed) {
        char b[256];
        std::snprintf(b, sizeof b, BARE.c_str(), seed);
        return spin(parse_world(b, "s"));
    };
    CHECK(at(5).rotation_h == at(5).rotation_h && at(5).obliquity_deg == at(5).obliquity_deg);   // seeded
    int differ = 0, steep = 0, small = 0;
    for (uint32_t s = 1; s <= 200; s++) {
        Spin p = at(s);
        differ += p.rotation_h != at(s + 1000).rotation_h;
        steep += p.obliquity_deg > 90;
        small += p.obliquity_deg < 20;
        CHECK(!p.rotation_set && !p.obliquity_set && !p.locked_set);
        CHECK(p.rotation_h >= 8 && (p.locked || p.rotation_h <= 200));
    }
    CHECK(differ > 190 && steep > 0 && small > 120);   // mostly small tilts, some on their side
    Spin set = spin(parse_world("look = 1\n[body]\nrotation_hours = 30\nobliquity_deg = 10\ntidally_locked = false\n", "s"));
    CHECK(set.rotation_h == 30 && set.obliquity_deg == 10 && !set.locked && set.rotation_set);   // file wins
    Spin lk = spin(parse_world("look = 1\n[body]\ntidally_locked = true\n[star]\nspectral_type = \"M5\"\ninsolation = 1\n", "s"));
    CHECK(lk.locked && std::abs(lk.rotation_h - lk.year_days * 24) < 1e-6 && lk.obliquity_deg == 0);   // locked: day is year
    // draw_order_fixed: setting the tilt leaves the drawn day and lock where they were.
    const std::string TILTED = "look = 1\nseed = %u\n[body]\nradius_km = 6000\ngravity = 9\nobliquity_deg = 40\n"
                               "[star]\nspectral_type = \"G2\"\ninsolation = 1\n";
    for (uint32_t s = 1; s <= 50; s++) {
        char b[256];
        std::snprintf(b, sizeof b, TILTED.c_str(), s);
        const Spin tilted = spin(parse_world(b, "s")), free = at(s);
        CHECK(tilted.obliquity_deg == 40 && tilted.rotation_h == free.rotation_h && tilted.locked == free.locked);
    }
    // envelope_day: a rocky file that is all envelope turns as a giant does.
    for (uint32_t s = 1; s <= 20; s++) {
        char b[160];
        std::snprintf(b, sizeof b, "look = 1\nseed = %u\n[body]\nradius_km = 20000\ngravity = 9\n[rock]\ncraters = 1\n", s);
        const Spin p = spin(parse_world(b, "e"));
        CHECK(p.locked || (p.rotation_h >= 8 && p.rotation_h <= 20));
    }
}

void losses(const std::string &dir)
{
    auto twin = [&](const char *name) { return load_world(dir + "/twins/" + name + "_twin.toml"); };
    const World mercury = twin("mercury"), venus = twin("venus"), earth = twin("earth"), mars = twin("mars"),
                moon = twin("moon");
    std::fprintf(stderr, "losses: iron Me %.1f V %.1f E %.1f Ma %.1f; water lost Ma %.2f V %.2f Mo %.3f; air lost Ma %.2f\n",
                 crust_iron(mercury), crust_iron(venus), crust_iron(earth), crust_iron(mars), water_lost_km(mars),
                 water_lost_km(venus), water_lost_km(moon), air_lost_bar(mars));
    CHECK(crust_iron(mercury) < 4 && crust_iron(mars) > 15);
    CHECK(crust_iron(earth) > 6 && crust_iron(earth) < 10 && crust_iron(venus) > 6 && crust_iron(venus) < 10);
    CHECK(water_lost_km(mars) >= 0.1 && air_lost_bar(mars) >= 0.3);    // an early wet Mars
    CHECK(water_lost_km(earth) < 0.02 && air_lost_bar(earth) < 0.02);
    CHECK(water_lost_km(venus) >= 0.05 && air_lost_bar(venus) < 0.1);   // its water boiled off; it kept its air
    CHECK(water_lost_km(mercury) < 0.02 && water_lost_km(moon) < 0.05);   // never wet
    CHECK(water_lost_km(parse_world("look = 1\n[history]\nwater_lost = 0.7\n", "w")) == 0.7);   // set wins
}

void conditions_test(const std::string &dir)
{
    auto twin = [&](const char *name) { return load_world(dir + "/twins/" + name + "_twin.toml"); };
    const World mercury = twin("mercury"), venus = twin("venus"), earth = twin("earth"), mars = twin("mars"),
                moon = twin("moon");
    for (const World *w : {&mercury, &venus, &earth, &mars, &moon}) {
        const Conditions c = conditions(*w);
        std::fprintf(stderr, "conditions: %-14s mean %.0f K, solar day %.4g h, daily swing %.0f K, wind %.1f m/s, boils %.0f K\n",
                     w->name.c_str(), c.mean_k, c.solar_day_h, c.daily_swing_k, c.wind_ms, c.boiling_k);
    }
    CHECK(conditions(mercury).daily_swing_k > 300 && conditions(moon).daily_swing_k > 200);
    CHECK(conditions(mars).daily_swing_k > 40 && conditions(mars).daily_swing_k < 150);
    CHECK(conditions(earth).daily_swing_k < 25 && conditions(venus).daily_swing_k < 5);
    CHECK(conditions(mars).wind_ms >= conditions(earth).wind_ms && conditions(earth).wind_ms > conditions(venus).wind_ms);
    CHECK(conditions(mercury).wind_ms == 0 && conditions(moon).wind_ms == 0);   // airless
    {   // winds_the_sun_can_drive: thick air under a faint sun hardly stirs (sand on Titan moves at ~1.4 m/s, and seldom does)
        World titan = earth;
        titan.numbers["star.insolation"] = 0.011, titan.numbers["body.radius_km"] = 2575, titan.numbers["body.gravity"] = 1.35;
        titan.numbers["body.rotation_hours"] = 382.7, titan.numbers["composition.atmosphere_bar"] = 1.5;
        std::fprintf(stderr, "conditions: Titan's wind %.2f m/s, Earth's %.2f\n", conditions(titan).wind_ms, conditions(earth).wind_ms);
        CHECK(conditions(titan).wind_ms > 0.5 && conditions(titan).wind_ms < 2);
        CHECK(conditions(earth).wind_ms > 9 && conditions(earth).wind_ms < 11);
    }
    const Conditions ce = conditions(earth), cm = conditions(mars), cv = conditions(venus);
    CHECK(liquid_water(ce, surface_k(earth, ce, 0)));                       // Earth's equator
    CHECK(!liquid_water(cm, surface_k(mars, cm, 0)) && cm.boiling_k == 0);   // below the triple point
    CHECK(!liquid_water(cv, surface_k(venus, cv, 0)));                      // past boiling
    CHECK(water_ice(surface_k(mars, cm, 80)) && !water_ice(surface_k(earth, ce, 0)));
    std::fprintf(stderr, "conditions: Earth's seasons %.1f K at 60 deg, %.1f K at 5 deg\n", seasonal_swing_k(earth, ce, 60),
                 seasonal_swing_k(earth, ce, 5));
    CHECK(seasonal_swing_k(earth, ce, 60) > 10 && seasonal_swing_k(earth, ce, 60) < 50);
    CHECK(seasonal_swing_k(earth, ce, 60) > seasonal_swing_k(earth, ce, 5));
    CHECK(std::isinf(conditions(parse_world("look = 1\n[body]\ntidally_locked = true\n", "l")).solar_day_h));
    CHECK(cv.solar_day_h < 96);   // retrograde: 1/(1/rot + 1/year), shorter than the day; prograde would be longer
    // boiling_edges: just above the triple point water boils no colder than it
    // freezes; past the critical point there is no liquid, however hot.
    auto air = [](double bar) {
        char b[96];
        std::snprintf(b, sizeof b, "look = 1\n[composition]\natmosphere_bar = %g\n", bar);
        return conditions(parse_world(b, "b"));
    };
    CHECK(air(0.007).boiling_k >= 273.15);
    CHECK(air(500).boiling_k <= 647.1 && !liquid_water(air(500), 700));
}

void regimes(const std::string &dir)
{
    auto twin = [&](const char *name) { return load_world(dir + "/twins/" + name + "_twin.toml"); };
    const World mercury = twin("mercury"), venus = twin("venus"), earth = twin("earth"), mars = twin("mars"),
                moon = twin("moon");
    for (const World *w : {&mercury, &venus, &earth, &mars, &moon})
        std::fprintf(stderr, "regimes: %-14s then %s (%.2f), now %s (%.2f)\n", w->name.c_str(),
                     regime_name(regime_basement(*w)), tectonics_basement(*w), regime_name(regime_now(*w)), tectonics(*w));
    CHECK(regime_basement(earth) == Regime::Plates && regime_now(earth) == Regime::Plates);
    // Mars then: its 0.53 of Earth's heat is under PLATES_FROM, so even wet it was a lid
    // (the rules' result, not a target).
    CHECK(regime_basement(mars) == Regime::Stagnant && regime_now(mars) == Regime::Stagnant);
    CHECK(regime_now(venus) == Regime::Episodic);
    CHECK(regime_basement(mercury) == Regime::Stagnant && regime_now(mercury) == Regime::Stagnant);
    CHECK(regime_basement(moon) == Regime::Stagnant && regime_now(moon) == Regime::Stagnant);
    World still = earth;
    still.numbers["history.tectonics"] = 0;
    // Forbidden plates, Earth's early heat overturns its lid; today's cool surface keeps it stagnant.
    CHECK(regime_basement(still) == Regime::Episodic && regime_now(still) == Regime::Stagnant);
    CHECK(std::string(regime_name(Regime::Episodic)) == "episodic lid");
    // The regime reaches the bake as a derived value, never a world-file key.
    bool listed = false;
    for (const Param &p : world_params())
        listed = listed || std::string(p.key) == "rock.basement_plates";
    CHECK(!listed);
}

// derive_lid_keys (lid basements, Task 1): a lid world shrinks as it cools,
// most where an iron core is big (Mercury ~5-7 km, Byrne et al. 2014); plates
// and an overturning lid release the strain; an episodic lid leaves tessera.
void derive_lid_keys(const std::string &dir)
{
    auto k = [&](const char *name) { return derive_rock_knobs(load_world(dir + "/twins/" + name + "_twin.toml")); };
    const auto mercury = k("mercury"), mars = k("mars"), moon = k("moon"), earth = k("earth"), venus = k("venus");
    std::fprintf(stderr, "derive_lid_keys: contraction Mercury %.2f, Mars %.2f, Moon %.2f, Earth %.2f km; "
                         "tessera Venus %.3f, Mars %.3f; shields Earth %.2f, Mars %.2f\n",
                 mercury.at("contraction"), mars.at("contraction"), moon.at("contraction"), earth.at("contraction"),
                 venus.at("tessera"), mars.at("tessera"), earth.at("shields"), mars.at("shields"));
    CHECK(mercury.at("contraction") >= 4 && mercury.at("contraction") <= 8);
    CHECK(mars.at("contraction") >= 0.5 && mars.at("contraction") <= 3);
    CHECK(moon.at("contraction") >= 0.1 && moon.at("contraction") <= 1.5);
    CHECK(earth.at("contraction") == 0);
    CHECK(venus.at("tessera") >= 0.05 && venus.at("tessera") <= 0.15);
    CHECK(mars.at("tessera") == 0 && earth.at("tessera") == 0);
    CHECK(earth.at("shields") == 0);
}

}   // namespace

// The report gives the climate model's mean (Task 6 of the climate plan): an
// all-sea run, the bake's land moves it a few K.
// derive_impacts: the surface's age stands in for the old crater density.
void derive_impacts(const std::string &dir)
{
    auto k = [&](const char *name) { return derive_rock_knobs(load_world(dir + "/twins/" + name + "_twin.toml")); };
    const auto venus = k("venus"), moon = k("moon"), earth = k("earth");
    std::fprintf(stderr, "world: surface ages, Venus %.2f, Moon %.2f Gyr; Earth's crater multiplier %.2f\n",
                 venus.at("surface_age_gyr"), moon.at("surface_age_gyr"), earth.at("craters"));
    CHECK(venus.at("surface_age_gyr") >= 0.3 && venus.at("surface_age_gyr") <= 0.8);
    CHECK(std::abs(moon.at("surface_age_gyr") - 4.5) < 1e-9);
    CHECK(earth.at("craters") == 1);
}

// derive_reports_impacts: the report says how old the surface is, the smallest
// crater the air allows, and the craters over 20 km the flux gives it.
void derive_reports_impacts(const std::string &dir)
{
    const std::string r = derive_report(load_world(dir + "/twins/venus_twin.toml"));
    auto value = [&](const char *label) {
        const auto at = r.find(label);
        return at == std::string::npos ? -1.0 : std::atof(r.c_str() + r.find_first_of("0123456789", at + std::strlen(label)));
    };
    const double surface = value("surface age"), smallest = value("smallest crater"), over20 = value("craters over 20 km");
    std::fprintf(stderr, "world: Venus twin's report, surface %.2f Gyr, smallest crater %.2f km, %.0f over 20 km\n",
                 surface, smallest, over20);
    CHECK(surface >= 0.3 && surface <= 0.8);
    CHECK(std::abs(smallest / 3 - 1) < 0.1);
    CHECK(over20 >= 150 && over20 <= 1500);
    CHECK(r.find("smallest crater") != std::string::npos && r.find("(air)") != std::string::npos);
}

void derive_reports_model(const std::string &dir)
{
    const std::string r = derive_report(load_world(dir + "/twins/earth_twin.toml"));
    const auto at = r.find("climate model mean");
    CHECK(at != std::string::npos);
    if (at != std::string::npos) {
        const double k = std::atof(r.c_str() + r.find_first_of("0123456789", at));
        std::fprintf(stderr, "world: Earth twin's report, climate model mean %.0f K\n", k);
        CHECK(std::abs(k - 288) < 6);
    }
    // A locked world's day and night are its own: no model line.
    CHECK(derive_report(load_world(dir + "/twins/mercury_twin.toml")).find("climate model mean") == std::string::npos);
}

void presets_and_seeds()
{
    for (const Preset &p : presets()) {   // every preset reads cleanly and stands as described
        const World w = parse_world("look = 1\npreset = \"" + std::string(p.name) + "\"\n", "x");
        const auto doubted = doubts(settled(w));
        for (const std::string &m : doubted)
            std::fprintf(stderr, "preset %s: %s\n", p.name, m.c_str());
        // Boiled seas are what the steam world is; nothing else is in doubt.
        const bool steam = std::string(p.name) == "veiled.steam";
        CHECK(w.warnings.empty() && doubted.size() == (steam ? 1u : 0u));
        CHECK(!steam || doubted[0].rfind("too hot for seas", 0) == 0);
        CHECK(is_giant(w) == (std::string(p.name).rfind("giant.", 0) == 0));
    }
    // the file's keys win over its preset's, whichever comes first
    const World w = parse_world("look = 1\nseed = 5\npreset = \"rocky.dusty\"\n[body]\nradius_km = 5000\n[seeds]\ncraters = 9\n", "x");
    CHECK(w.numbers.at("body.radius_km") == 5000 && w.numbers.at("star.insolation") == 0.43);
    CHECK(part_seed(w, "craters") == 9 && part_seed(w, "terrain") == 5 && part_seed(w, "weather") == 5);
    const auto d = rocky_description(w);
    CHECK(d.seed == 5 && d.crater_seed == 9u && d.weather_seed == 5u);
    bool threw = false;
    try {
        parse_world("look = 1\npreset = \"rocky.dusky\"\n", "x");
    } catch (const WorldError &e) {
        threw = std::string(e.what()).find("rocky.dusty") != std::string::npos;
    }
    CHECK(threw);
}

int main(int argc, char **argv)
{
    basics();
    presets_and_seeds();
    table();
    derived();
    knobs();
    sizes();
    gases();
    locked_and_eddies();
    life_and_warnings();
    heat_and_age();
    ice_air_water();
    giants();
    processes(argc > 1 ? argv[1] : "worlds");
    draws();
    stars();
    spins();
    if (argc > 1)
        shipped_worlds(argv[1]);
    if (argc > 1)
        losses(argv[1]);
    if (argc > 1)
        conditions_test(argv[1]);
    if (argc > 1)
        regimes(argv[1]);
    if (argc > 1)
        derive_reports_model(argv[1]);
    if (argc > 1)
        derive_lid_keys(argv[1]);
    if (argc > 1)
        derive_impacts(argv[1]);
    if (argc > 1)
        derive_reports_impacts(argv[1]);
    return test_result("world");
}
