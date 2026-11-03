// The ring, lifted from fluid_advect's tools/rings.py, checked against
// rings.py itself: tests/data/ring_reference.txt (make_ring_reference.py)
// holds every ringed description in fluid_advect and a few variations, with
// a hash of the texture rings.py writes for each and the ring's radii. The
// lift must give the same bytes and the same radii.
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

#include "check.hpp"
#include "flow/rings.hpp"

using namespace ecumene;

namespace {

uint64_t fnv(const std::vector<unsigned char> &data)
{
    uint64_t h = 0xcbf29ce484222325ULL;
    for (unsigned char b : data)
        h = (h ^ b) * 0x100000001b3ULL;
    return h;
}

void reference(const std::string &path)
{
    std::ifstream in(path);
    CHECK(bool(in));
    std::string line;
    int cases = 0, exact = 0;
    while (std::getline(in, line)) {
        std::size_t bar = line.find(" | ");
        if (line.empty() || bar == std::string::npos)
            continue;
        std::istringstream head(line.substr(0, bar)), tail(line.substr(bar + 3));
        std::string name, given;
        head >> name >> given;
        flow::GiantDescription d;
        std::istringstream items(given);
        std::string item;
        while (std::getline(items, item, ',')) {
            std::size_t eq = item.find('=');
            std::string k = item.substr(0, eq);
            double v = std::strtod(item.c_str() + eq + 1, nullptr);
            if (k == "seed")
                d.seed = uint32_t(v);
            else
                d.values[k] = v;
        }
        std::string hash;
        double inner, outer, roche, ice, w0, w1;
        tail >> hash >> inner >> outer >> roche >> ice >> w0 >> w1;
        flow::Ring r = flow::make_ring(d);
        char got[17];
        std::snprintf(got, sizeof got, "%016llx", (unsigned long long)fnv(r.rgba));
        const bool same = r.size == 512 && hash == got && r.inner == inner && r.outer == outer &&
                          r.roche == roche && r.ice == ice && r.window_inner == w0 && r.window_outer == w1;
        if (!same)
            std::fprintf(stderr, "rings: %s differs: hash %s want %s, inner %.17g want %.17g, roche %.17g want %.17g\n",
                         name.c_str(), got, hash.c_str(), r.inner, inner, r.roche, roche);
        cases++;
        exact += same;
    }
    std::fprintf(stderr, "rings: %d of %d descriptions give rings.py's texture and radii exactly\n", exact, cases);
    CHECK(cases >= 10 && exact == cases);
}

void no_ring()
{
    flow::GiantDescription d;
    d.values["temperature"] = 135;
    CHECK(flow::make_ring(d).size == 0);   // rings defaults to 0
}

// A ring fades as it heats past ~1300 K rather than vanishing at once.
void sublimes()
{
    auto cover = [](double kelvin) {
        flow::GiantDescription d;
        d.values = {{"rings", 1}, {"temperature", kelvin}, {"radius_km", 60268}, {"gravity", 10.44}, {"rotation_h", 10.66}};
        flow::Ring r = flow::make_ring(d);
        double sum = 0;
        for (std::size_t t = 3; t < r.rgba.size(); t += 4)
            sum += r.rgba[t];
        return sum;
    };
    double c1150 = cover(1150), c1290 = cover(1290), c1310 = cover(1310), c1400 = cover(1400);
    std::fprintf(stderr, "rings: cover at 1150, 1290, 1310, 1400 K: %.0f %.0f %.0f %.0f\n", c1150, c1290, c1310, c1400);
    CHECK(c1150 > c1290 && c1290 > c1310 && c1310 > 0 && c1400 == 0);
    CHECK(c1290 - c1310 < 0.25 * c1150);   // no jump at 1300 K
}

}   // namespace

int main(int argc, char **argv)
{
    no_ring();
    sublimes();
    if (argc > 1)
        reference(argv[1]);
    return test_result("rings");
}
