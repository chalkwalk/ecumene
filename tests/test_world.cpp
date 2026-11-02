// World files: reading, checking, and the parameter table they are checked
// against.

#include <filesystem>
#include <string>

#include "check.hpp"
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

}   // namespace

int main(int argc, char **argv)
{
    basics();
    table();
    if (argc > 1)
        shipped_worlds(argv[1]);
    return test_result("world");
}
