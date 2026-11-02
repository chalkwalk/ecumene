// The gas giant derivation, lifted from fluid_advect's tools/new_planet.py,
// checked against new_planet.py itself: tests/data/giant_reference.txt holds
// each of fluid_advect's descriptions (planets/desc, and the generated
// planets/gen/*.planet, 6f601ac) with the cloud family and the options
// new_planet.py derived from it. They must match character for character,
// which also checks the Python-compatible random generator. Then the options
// must parse into the simulation's parameters. With a second argument, the
// world files there (worlds/giants) must give the same options as the
// descriptions they were made from.

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>

#include "check.hpp"
#include "core/bake.hpp"
#include "core/world.hpp"
#include "flow/giant.hpp"

using namespace ecumene;
using namespace ecumene::flow;

int main(int argc, char **argv)
{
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
            CHECK(native.family == got.family && native.jets == got.jets);
            CHECK(native.options != got.options);
            SimParams q;
            apply_options(native.options, q);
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
                bool same = derive_giant(giant_description(w), GiantRandom::Python).options == it->second;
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
