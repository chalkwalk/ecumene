// World files: reading, checking, and the parameter table they are checked
// against.

#include <cmath>
#include <filesystem>
#include <string>

#include "check.hpp"
#include "core/bake.hpp"
#include "core/derive.hpp"
#include "rock/rocky.hpp"
#include "core/params.hpp"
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
    for (const auto &e : std::filesystem::directory_iterator(dir))
        if (e.path().extension() == ".toml") {
            World w = load_world(e.path().string());
            CHECK(w.warnings.empty());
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
    CHECK(giant_top_k(1e6) == 2000 && giant_top_k(1e-9) == 50);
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
    CHECK(earth.at("continents") > 0.9 && earth.at("craters") < 0.05);
    auto venus = K(VENUS);   // venus_like
    CHECK(venus.at("craters") >= 0.01 && venus.at("craters") <= 0.3);
    CHECK(venus.at("volcanism") > 0.4 && venus.at("continents") < 0.1 && venus.at("shields") >= 3);
    auto io = K(IO);   // io_like
    CHECK(io.at("craters") < 0.05 && io.at("volcanism") > 0.4 && io.at("ice") == 0);
    // older_more_craters, tidal_resurfaces
    CHECK(K("[body]\nradius_km = 1737\ngravity = 1.62\nage_gyr = 1\n").at("craters") < moon.at("craters"));
    CHECK(K("[body]\nradius_km = 1737\ngravity = 1.62\ntidal_heating = 1\n").at("craters") < moon.at("craters"));
    // explicit_history_key_wins
    CHECK(K(EARTH + "[history]\ntectonics = 0\n").at("continents") == 0);
}

}   // namespace

int main(int argc, char **argv)
{
    basics();
    table();
    derived();
    knobs();
    heat_and_age();
    if (argc > 1)
        shipped_worlds(argv[1]);
    return test_result("world");
}
