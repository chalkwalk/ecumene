// Lakes on nearly dry worlds (src/rock/pools.*).
#include "check.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "rock/pools.hpp"

using namespace ecumene;
using namespace ecumene::rock;

namespace {

double angle(const Vec3 &a, const Vec3 &b) { return std::acos(std::clamp(a.x * b.x + a.y * b.y + a.z * b.z, -1.0, 1.0)); }

struct Bowl {
    Vec3 c;
    double radius, deep_km;
};

// A plain sloping gently off the bowls' rims, so each keeps its own catchment.
std::vector<float> ground(const Grid &g, const std::vector<Bowl> &bowls)
{
    std::vector<float> h(g.dir.size());
    for (std::size_t t = 0; t < h.size(); t++) {
        double z = 1;
        for (const Bowl &b : bowls) {
            const double x = angle(g.dir[t], b.c) / b.radius;
            if (x < 1)
                z = 1 - b.deep_km * (1 - x * x);
        }
        h[t] = float(z);
    }
    return h;
}

struct Lake {
    double area = 0, km3 = 0;
};
Lake lake_in(const Grid &g, const std::vector<float> &h, const Pools &p, const Bowl &b)
{
    Lake l;
    for (std::size_t t = 0; t < h.size(); t++)
        if (p.level_km[t] > h[t] && angle(g.dir[t], b.c) < b.radius)
            l.area += g.area_km2[t], l.km3 += (p.level_km[t] - h[t]) * g.area_km2[t];
    return l;
}

}   // namespace

int main()
{
    const Grid g = make_grid(48, 2575);
    double sphere = 0;
    for (double a : g.area_km2)
        sphere += a;
    const Bowl pole{{0, 1, 0}, 0.4, 0.5}, middle{{1, 0, 0}, 0.4, 0.5}, south{{0, -1, 0}, 0.4, 0.5};
    const std::vector<float> h = ground(g, {pole, middle, south});
    std::vector<float> rain(h.size()), loss(h.size(), 1.0f);
    for (std::size_t t = 0; t < h.size(); t++)
        rain[t] = 0.2f + float(std::abs(g.dir[t].y) > 0.8 ? 1.5 : 0) + float(g.dir[t].y < -0.8 ? 0.5 : 0);

    // lakes_hold_the_water, wet_places_have_them
    for (double km : {0.002, 0.01}) {
        const Pools p = pool_lakes(g, h, rain, loss, km);
        const Lake n = lake_in(g, h, p, pole), m = lake_in(g, h, p, middle), s = lake_in(g, h, p, south);
        std::fprintf(stderr, "pools: %.3f km: air %.3f, lakes over %.4f; pole %.0f km2, middle %.0f, wetter pole %.0f\n", km, p.wetness, p.share, n.area, m.area, s.area);
        CHECK_NEAR(p.held_km3 / (km * sphere), 1, 0.05);
        CHECK_NEAR((n.km3 + m.km3 + s.km3) / p.held_km3, 1, 1e-6);
        CHECK(n.area > 3 * m.area && s.area > n.area);
    }
    // more water is wetter air and wider lakes
    const Pools little = pool_lakes(g, h, rain, loss, 0.002), more = pool_lakes(g, h, rain, loss, 0.01);
    CHECK(more.wetness > little.wetness && more.share > little.share);

    // spills_over: rain on one shallow bowl alone; once it is full the deep dry one beside it gets the rest.
    const Bowl shallow{{0, 1, 0}, 0.3, 0.05}, deep{{std::sin(0.65), std::cos(0.65), 0}, 0.3, 1.0};
    std::vector<float> two = ground(g, {shallow, deep});
    for (std::size_t t = 0; t < two.size(); t++) {
        const double off = std::min(angle(g.dir[t], shallow.c), angle(g.dir[t], deep.c));
        two[t] += float(std::max(off - 0.35, 0.0));   // high ground round the pair
        rain[t] = angle(g.dir[t], shallow.c) < 0.3 ? 3.0f : 0.0f;
    }
    double most = 0;
    for (std::size_t t = 0; t < two.size(); t++)
        most += angle(g.dir[t], shallow.c) < 0.3 ? std::max(1 - two[t], 0.0f) * g.area_km2[t] : 0;
    const Pools under = pool_lakes(g, two, rain, loss, 0.5 * most / sphere), over = pool_lakes(g, two, rain, loss, 1.5 * most / sphere);
    std::fprintf(stderr, "pools: under full, the deep bowl has %.1f km3; over, %.1f of %.1f\n", lake_in(g, two, under, deep).km3, lake_in(g, two, over, deep).km3, over.held_km3);
    CHECK(under.held_km3 > 0 && lake_in(g, two, under, deep).km3 < 0.02 * under.held_km3);
    CHECK(lake_in(g, two, over, deep).km3 > 0.2 * over.held_km3);
    CHECK(over.wetness > under.wetness);

    // hollows_where_it_is_wet: rain dissolves soluble ground into closed hollows, and lakes stand in them;
    // where it is dry the ground stays as it was. Rock that doesn't dissolve is untouched.
    std::vector<float> flat(h.size()), kept;
    for (std::size_t t = 0; t < h.size(); t++)
        flat[t] = float(1 - 0.6 * std::abs(g.dir[t].y)), rain[t] = std::abs(g.dir[t].y) > 0.8 ? 1.6f : 0.1f;   // the wet poles drain
    kept = flat;
    const Pools runs_off = pool_lakes(g, flat, rain, loss, 0.001);
    CHECK(dissolve_hollows(g, kept, rain, loss, 0.001, 0, 7).level_km == runs_off.level_km && kept == flat);
    const Pools karst = dissolve_hollows(g, kept, rain, loss, 0.001, 0.3, 7);
    double wet_cut = 0, dry_cut = 0, wet_all = 0, dry_all = 0;
    for (std::size_t t = 0; t < h.size(); t++) {
        const bool wet = std::abs(g.dir[t].y) > 0.8;
        (wet ? wet_cut : dry_cut) += (flat[t] - kept[t]) * g.area_km2[t], (wet ? wet_all : dry_all) += g.area_km2[t];
        CHECK(kept[t] <= flat[t] && kept[t] >= flat[t] - 0.301f);
    }
    std::fprintf(stderr, "pools: hollows %.0f m deep on average where wet, %.1f m where dry; lakes %.4f, were %.4f\n", 1000 * wet_cut / wet_all, 1000 * dry_cut / dry_all, karst.share, runs_off.share);
    CHECK(wet_cut / wet_all > 0.02 && dry_cut / dry_all < 0.1 * wet_cut / wet_all);
    CHECK_NEAR(karst.held_km3 / (0.001 * sphere), 1, 0.05);

    // no_water
    CHECK(pool_lakes(g, h, rain, loss, 0).share == 0);
    return test_result("pools");
}
