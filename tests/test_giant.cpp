// The gas giant derivation, lifted from fluid_advect's tools/new_planet.py,
// checked against new_planet.py itself: tests/data/giant_reference.txt holds
// each of fluid_advect's descriptions (planets/desc, and the generated
// planets/gen/*.planet, 6f601ac) with the cloud family and the options
// new_planet.py derived from it. They must match character for character,
// which also checks the Python-compatible random generator. Then the options
// must parse into the simulation's parameters. With a second argument, the
// world files there (worlds/giants) must give the same options as the
// descriptions they were made from.

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>

#include "check.hpp"
#include "core/cube.hpp"
#include "flow/look.hpp"
#include "core/bake.hpp"
#include "core/world.hpp"
#include "flow/giant.hpp"

using namespace ecumene;
using namespace ecumene::flow;

// The largest colour step allowed between planets 0.5% apart in temperature.
// The largest palette channel step allowed between neighbouring planets along
// a sweep: 0.5% of temperature, or 1/400 of any other key's realistic range.
constexpr int MAX_PALETTE_STEP = 8;

namespace {

// The band palette a derivation gives: 181 rgb triples, 0..255.
std::vector<int> palette_of(const GiantOptions &g)
{
    std::vector<int> out;
    std::size_t at = g.options.find("--palette ");
    std::size_t end = g.options.find(' ', at + 10);
    std::string pal = g.options.substr(at + 10, end - at - 10);
    std::size_t i = 0;
    while (i < pal.size()) {
        std::size_t c = pal.find(':', i);
        for (int k = 0; k < 3; k++)
            out.push_back(std::stoi(pal.substr(c + 1 + std::size_t(2 * k), 2), nullptr, 16));
        i = pal.find(',', c);
        if (i == std::string::npos)
            break;
        ++i;
    }
    return out;
}

// The largest change of any band colour channel between neighbouring planets
// along a sweep of cloud-top temperature, 50 to 2000 K in steps of 0.5%.
int temperature_seam(GiantRandom random, double *at_k)
{
    int worst = 0;
    std::vector<int> prev;
    for (double t = 50; t <= 2000; t *= 1.005) {
        GiantDescription d;
        d.values["temperature"] = t;
        std::vector<int> pal = palette_of(derive_giant(d, random));
        if (!prev.empty())
            for (std::size_t i = 0; i < pal.size() && i < prev.size(); i++)
                if (std::abs(pal[i] - prev[i]) > worst)
                    worst = std::abs(pal[i] - prev[i]), *at_k = t;
        prev = pal;
    }
    return worst;
}

// For each giant key, the largest palette step along 400 steps of its
// realistic range, the rest at their defaults (GIANT_SEAMS=1: a report).
// Returns the worst over the continuous keys; counts and styles (integer
// keys, such as the polar style) step by design.
int seam_report(std::string *worst_key)
{
    int worst_continuous = 0;
    std::vector<std::pair<int, std::string>> rows;
    for (const GiantParam &g : giant_params()) {
        if (g.ring || g.high <= g.low)
            continue;
        int worst = 0, njets = -1, jet_changes = 0;
        double at = 0;
        std::vector<int> prev;
        const int n = std::getenv("GIANT_SEAMS_N") ? std::atoi(std::getenv("GIANT_SEAMS_N")) : 400;
        for (int i = 0; i <= n; i++) {
            double v = g.low + (g.high - g.low) * i / double(n);
            GiantDescription d;
            d.values[g.key] = g.integer ? std::round(v) : v;
            GiantOptions o = derive_giant(d);
            if (njets >= 0 && o.jets != njets)
                ++jet_changes;
            njets = o.jets;
            std::vector<int> pal = palette_of(o);
            if (!prev.empty())
                for (std::size_t k = 0; k < pal.size() && k < prev.size(); k++)
                    if (std::abs(pal[k] - prev[k]) > worst)
                        worst = std::abs(pal[k] - prev[k]), at = v;
            prev = pal;
        }
        char buf[200];
        std::snprintf(buf, sizeof buf, "%-16s worst palette step %3d/255 at %-10.4g jet count changes %d", g.key, worst, at,
                      jet_changes);
        rows.push_back({worst, buf});
        if (!g.integer && worst > worst_continuous)
            worst_continuous = worst, *worst_key = g.key;
    }
    std::sort(rows.rbegin(), rows.rend());
    if (std::getenv("GIANT_SEAMS"))
        for (const auto &r : rows)
            std::fprintf(stderr, "seams: %s\n", r.second.c_str());
    return worst_continuous;
}

}   // namespace

// methane_streaks: a cold giant's white clouds are thin streaks along its
// latitudes, over a few hundredths of it, in belts and not everywhere; each seed its own.
void methane_streaks()
{
    const int n = 192;
    auto baked = [&](uint32_t seed) {
        BakedWorld b;
        b.size = n;
        b.albedo.assign(std::size_t(6 * n * n) * 4, 0.3f), b.normal.assign(b.albedo.size(), 0.0f), b.orm.assign(b.albedo.size(), 1.0f);
        flow::GiantLook look;
        look.streaks = 0.7, look.seed = seed;
        flow::apply_look(b, look);
        return b;
    };
    const BakedWorld b = baked(1), other = baked(2);
    CHECK(b.clouds.size() == b.albedo.size());
    if (b.clouds.empty())
        return;
    double sphere = 0, white = 0, along = 0, across = 0, both = 0;
    std::vector<double> row(36), row_w(36);
    for (int f = 0; f < 6; f++)
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++) {
                const Vec3 d = cube_texel_direction(f, i, j, n);
                const double w = cube_texel_solid_angle(i, j, n), c = b.clouds[std::size_t((f * n + j) * n + i) * 4 + 3];
                const int k = std::min(35, int((std::asin(std::clamp(d.y, -1.0, 1.0)) / 3.14159265 + 0.5) * 36));
                sphere += w, white += w * c, row[std::size_t(k)] += w * c, row_w[std::size_t(k)] += w;
                both += w * c * other.clouds[std::size_t((f * n + j) * n + i) * 4 + 3];
                if (f != 2 && f != 3 && std::abs(j - n / 2) < n / 3 && std::abs(i - n / 2) < n / 3) {   // a side face's rows run nearly east
                    const std::size_t t = std::size_t((f * n + j) * n + i) * 4 + 3;
                    along += std::pow(b.clouds[t + 16] - c, 2), across += std::pow(b.clouds[t + std::size_t(n) * 16] - c, 2);
                }
            }
    std::vector<double> share;
    for (std::size_t k = 0; k < 36; k++)
        share.push_back(row[k] / row_w[k]);
    std::sort(share.begin(), share.end());
    std::fprintf(stderr, "giant: methane streaks over %.3f of the world; changing %.2f times as fast across as along; the clearest third of its latitudes %.4f\n",
                 white / sphere, across / along, share[12]);
    CHECK(white / sphere > 0.01 && white / sphere < 0.05);
    CHECK(across > 2.5 * along);
    CHECK(share[12] < 0.3 * white / sphere);
    CHECK(both < 0.5 * white);
}

int main(int argc, char **argv)
{
    methane_streaks();
    if (argc < 2) {
        std::fprintf(stderr, "usage: test_giant REFERENCE.txt\n");
        return 2;
    }
    std::ifstream in(argv[1]);
    CHECK(bool(in));
    std::string line, name;
    GiantDescription desc;
    std::string family;
    int planets = 0, matched = 0;
    std::map<std::string, std::string> expected_by_name;
    while (std::getline(in, line)) {
        if (line.rfind("planet ", 0) == 0) {
            name = line.substr(7);
            desc = {};
            continue;
        }
        if (line.rfind("family ", 0) == 0 && line.find('=') == std::string::npos) {
            family = line.substr(7);
            continue;
        }
        if (line.rfind("options ", 0) == 0) {
            std::string expected = line.substr(8);
            expected_by_name[name] = expected;
            ++planets;
            GiantOptions got = derive_giant(desc, GiantRandom::Python);
            bool ok = got.options == expected && got.family == family;
            if (ok)
                ++matched;
            else if (planets - matched <= 3) {
                std::size_t i = 0;
                while (i < expected.size() && i < got.options.size() && expected[i] == got.options[i])
                    ++i;
                std::fprintf(stderr, "%s: family %s/%s, options differ at %zu:\n  want ...%s\n  got  ...%s\n",
                             name.c_str(), got.family.c_str(), family.c_str(), i,
                             expected.substr(i > 40 ? i - 40 : 0, 120).c_str(),
                             got.options.substr(i > 40 ? i - 40 : 0, 120).c_str());
            }
            SimParams p;
            apply_options(got.options, p);
            CHECK(p.solver);
            CHECK(!p.flow.jetStops.empty() && p.flow.paletteStops.size() == 181);
            // Ecumene's own generator: the same planet's structure, other draws.
            GiantOptions native = derive_giant(desc);
            // Native jets are fractional (a jet grows in from the pole) and
            // families blend near their boundaries: close, not equal.
            CHECK(std::abs(native.jets - got.jets) <= 1);
            if (native.family != got.family)
                std::fprintf(stderr, "%s: native family %s, new_planet.py's %s\n", name.c_str(), native.family.c_str(),
                             got.family.c_str());
            CHECK(native.options != got.options);
            SimParams q;
            apply_options(native.options, q);
            // stripes_keep_the_hue: neighbouring latitudes differ in lightness as the draw has it, but
            // not each in a colour of its own: one gas and one haze colour them all.
            double hue = 0;
            const auto &ps = q.flow.paletteStops;
            for (std::size_t k = 1; k < ps.size(); k++) {
                const auto &x = ps[k - 1], &y = ps[k];   // latitude, red, green, blue
                hue = std::max(hue, double(std::abs((x[1] / x[3]) / (y[1] / y[3]) - 1)));
            }
            if (name == "neptune" || name == "uranus") {
                std::fprintf(stderr, "%s: red over blue steps by at most %.3f from a degree to the next\n", name.c_str(), hue);
                CHECK(hue < 0.04);
            }
            continue;
        }
        std::size_t eq = line.find('=');
        CHECK(eq != std::string::npos);
        std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        k.erase(k.find_last_not_of(' ') + 1);
        v.erase(0, v.find_first_not_of(' '));
        if (k == "family")
            desc.family = v;
        else if (k == "seed")
            desc.seed = uint32_t(std::strtod(v.c_str(), nullptr));
        else
            desc.values[k] = std::strtod(v.c_str(), nullptr);
    }
    std::fprintf(stderr, "giant: %d of %d descriptions give new_planet.py's options exactly\n", matched, planets);
    std::string seam_key;
    int seam = seam_report(&seam_key);
    std::fprintf(stderr, "giant: every continuous key, largest palette step over 1/400 of its range: %d/255 (%s)\n", seam,
                 seam_key.c_str());
    CHECK(seam <= MAX_PALETTE_STEP);
    {
        // Continuity in temperature: new_planet.py switches cloud family at
        // 100, 200, 350, 900 and 1400 K; Ecumene blends across each.
        double at_before = 0, at_after = 0;
        int before = temperature_seam(GiantRandom::Python, &at_before);
        int after = temperature_seam(GiantRandom::Native, &at_after);
        std::fprintf(stderr,
                     "giant: temperature sweep, largest colour step between neighbours (0.5%% apart): "
                     "%d/255 at %.0f K in new_planet.py's way, %d/255 at %.0f K blended\n",
                     before, at_before, after, at_after);
        CHECK(after <= MAX_PALETTE_STEP);
    }
    CHECK(planets > 50);
    CHECK(matched == planets);
    if (argc > 2) {
        int worlds = 0;
        for (const auto &e : std::filesystem::directory_iterator(argv[2])) {
            World w = load_world(e.path().string());
            for (const std::string &warning : w.warnings)
                std::fprintf(stderr, "%s: %s\n", w.name.c_str(), warning.c_str());
            CHECK(w.warnings.empty());
            CHECK(is_giant(w));
            auto it = expected_by_name.find(w.name);
            CHECK(it != expected_by_name.end());
            if (it != expected_by_name.end()) {
                // Keys a world file departs from its fluid_advect description on
                // purpose, with the description's value: Saturn's band contrast
                // matches OPAL's (the user's choice, 2026-11-05; 0.3 was an estimate); Jupiter's
                // equatorial jet spans its measured winds' first troughs (~17 deg).
                static const std::map<std::string, std::map<std::string, double>> departures = {
                    {"saturn",
                     {{"band_contrast", 0.3},
                      {"polar_dark", 0.5},
                      {"polar_north", 0.0},
                      {"polar_south", 0.0},
                      {"haze", 0.45},
                      {"detail", 0.45},
                      {"turbulence", 0.4},
                      {"ring_tau", 0.8}}},
                    {"jupiter",
                     {{"equator_width", 10.0},
                      {"polar_dark", 0.5},
                      {"polar_north", 0.0},
                      {"polar_south", 0.0},
                      {"palette_contrast", 1.0},
                      {"saturation", 1.0},
                      {"turbulence", 0.75},
                      {"detail", 0.7},
                      {"storm_tone", 0.0},
                      {"wave_trains", 0.0},
                      {"outbreaks", 0.0}}},
                    {"neptune", {{"hue", 12.0}, {"saturation", 1.4}, {"detail", 0.6}, {"band_contrast", 0.3}}}};
                GiantDescription d = giant_description(w, false);   // the model, not derived defaults
                if (auto dep = departures.find(w.name); dep != departures.end())
                    for (const auto &[key, was] : dep->second)
                        d.values[key] = was;
                // Pinned in the files at what the physics gave them before the
                // seed drew a giant's weather; the descriptions leave them out.
                static const std::map<std::string, std::vector<std::string>> pinned = {
                    {"jupiter", {"eddy_size"}},
                    {"saturn", {"eddy_size"}},
                    {"uranus", {"eddy_size", "turbulence"}},
                    {"neptune", {"eddy_size", "turbulence", "haze"}}};
                if (auto pin = pinned.find(w.name); pin != pinned.end())
                    for (const std::string &key : pin->second)
                        d.values.erase(key);
                bool same = derive_giant(d, GiantRandom::Python).options == it->second;
                if (!same)
                    std::fprintf(stderr, "%s: the world file's options differ\n", w.name.c_str());
                CHECK(same);
            }
            ++worlds;
        }
        std::fprintf(stderr, "giant: %d world files give their descriptions' options\n", worlds);
        CHECK(worlds > 0);
    }
    return test_result("giant");
}
