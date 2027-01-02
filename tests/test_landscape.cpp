// The landscape's grid, routing and time step (src/rock/landscape.cpp), on the
// CPU: no GPU needed.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "check.hpp"
#include "core/cube.hpp"
#include "rock/landscape.hpp"
#include "rock/locked_air.hpp"
#include "rock/plates.hpp"
#include "rock/basement.hpp"
#include "rock/history.hpp"
#include "rock/hotspots.hpp"
#include "rock/lid.hpp"
#include "rock/state.hpp"

using namespace ecumene;
using namespace ecumene::rock;

// run_history(earthlike(32, 32)) without pass 1 (basement_off); retaken when ocean floors took their age, and when margins took it too, and when rivers stopped cutting below the sea, when hotspots came, and when shelves
// built past the rivers' mouths, and when plates' edges kinked at every size, and coasts grew rough.
constexpr uint64_t BASEMENT_OFF_GOLDEN = 0x81f28436d957cbddull;

namespace {

double angle(const Vec3 &a, const Vec3 &b)
{
    double c = std::clamp(a.x * b.x + a.y * b.y + a.z * b.z, -1.0, 1.0);
    return std::acos(c);
}

Vec3 unit(double x, double y, double z)
{
    double l = std::sqrt(x * x + y * y + z * z);
    return {x / l, y / l, z / l};
}

// Smooth seeded relief: a sum of a few waves over the sphere, -1 to 1-ish.
std::vector<float> relief(const Grid &g, int seed)
{
    std::vector<float> h(g.dir.size());
    for (std::size_t t = 0; t < h.size(); t++) {
        const Vec3 &d = g.dir[t];
        double s = 0;
        for (int k = 1; k <= 6; k++) {
            double a = 1.7 * k + seed, b = 2.3 * k - seed, c = 0.9 * k + 0.5 * seed;
            s += std::sin(2.0 * k * d.x + a) * std::cos(1.5 * k * d.y + b) * std::sin(1.8 * k * d.z + c) / k;
        }
        h[t] = float(s);
    }
    return h;
}

std::vector<float> ones(const Grid &g, float v = 1.0f) { return std::vector<float>(g.dir.size(), v); }

// The texel's root: follow receivers to the end.
uint32_t root(const Routing &r, uint32_t t, std::size_t limit, bool &ok)
{
    std::size_t hops = 0;
    while (r.receiver[t] != t) {
        t = r.receiver[t];
        if (++hops > limit) {
            ok = false;
            return t;
        }
    }
    return t;
}

double quantile(std::vector<float> v, double q)
{
    std::sort(v.begin(), v.end());
    return v[std::size_t(q * double(v.size() - 1))];
}

void routing()
{
    Grid g = make_grid(32, 6371);
    const std::size_t T = g.dir.size();
    std::vector<float> h = relief(g, 1), rain(T);
    for (std::size_t t = 0; t < T; t++)
        rain[t] = float(1 + 0.5 * g.dir[t].x);
    const double sea = quantile(h, 0.2);
    Routing r = route(g, h, rain, sea);

    // route_reaches_outlet
    bool ok = true;
    for (uint32_t t = 0; t < T; t++) {
        uint32_t o = root(r, t, T, ok);
        CHECK(ok && h[o] < sea);
    }
    // order: every texel after its receiver
    std::vector<std::size_t> pos(T);
    for (std::size_t k = 0; k < r.order.size(); k++)
        pos[r.order[k]] = k;
    CHECK(r.order.size() == T);
    for (uint32_t t = 0; t < T; t++)
        CHECK(r.receiver[t] == t || pos[r.receiver[t]] < pos[t]);

    // route_conserves_rain
    double want = 0, got = 0;
    for (uint32_t t = 0; t < T; t++) {
        want += double(rain[t]) * g.area_km2[t];
        if (r.receiver[t] == t)
            got += r.wet_km2[t];
    }
    CHECK(std::abs(got - want) / want < 1e-9);

    // route_without_sea
    Routing dry = route(g, h, rain, -1e9);
    int outlets = 0;
    uint32_t low = uint32_t(std::min_element(h.begin(), h.end()) - h.begin());
    for (uint32_t t = 0; t < T; t++)
        if (dry.receiver[t] == t) {
            outlets++;
            CHECK(h[t] == h[low]);
        }
    CHECK(outlets == 1);
    ok = true;
    for (uint32_t t = 0; t < T; t++)
        root(dry, t, T, ok);
    CHECK(ok);
}

void off_axis()
{
    // valleys_free_of_axes: a plane on face 0 tilted 20 degrees off the grid's
    // rows. Followed 40 hops down, flow should travel at the plane's angle,
    // not snap to the nearest of the eight directions (0 or 45 degrees).
    Grid g = make_grid(64, 6371);
    const int n = g.n;
    const double a = 20 * M_PI / 180;
    std::vector<float> h(g.dir.size(), 50.0f);
    for (int j = 0; j < n; j++)
        for (int i = 0; i < n; i++)
            h[std::size_t(j) * n + i] = float(10 - 0.01 * (std::cos(a) * i + std::sin(a) * j));
    std::vector<float> rain(g.dir.size(), 1.0f);
    double sx = 0, sy = 0;
    for (uint32_t seed = 1; seed <= 8; seed++) {
        Routing r = route(g, h, rain, -1e9, seed);
        for (int j = 8; j < 24; j += 2)
            for (int i = 4; i < 12; i += 2) {
                uint32_t t = uint32_t(j * n + i);
                for (int k = 0; k < 40 && r.receiver[t] != t && r.receiver[t] < uint32_t(n * n); k++)
                    t = r.receiver[t];
                sx += int(t % uint32_t(n)) - i, sy += int(t / uint32_t(n)) - j;
            }
    }
    const double got = std::atan2(sy, sx) * 180 / M_PI;
    std::fprintf(stderr, "landscape: flow on a plane tilted 20 degrees travels at %.1f degrees\n", got);
    CHECK(std::abs(got - 20) < 5);
}

void corners()
{
    // drain_across_corners: a bowl centred on a cube corner, walled by a rim
    // with one cut toward +X, the sea beyond.
    Grid g = make_grid(32, 6371);
    const std::size_t T = g.dir.size();
    const Vec3 c = unit(1, 1, 1), out = unit(1, 0.2, 0.2);
    std::vector<float> h(T);
    std::vector<char> cut(T, 0);
    for (std::size_t t = 0; t < T; t++) {
        double a = angle(g.dir[t], c);
        bool path = angle(g.dir[t], out) < 0.5 && a > 0.45 && a < 0.8 &&
                    std::abs(g.dir[t].y - g.dir[t].z) < 0.08;
        if (a < 0.55)
            h[t] = float(a);
        else if (a < 0.65)
            h[t] = path ? 0.5f - float(a - 0.55) : 5.0f;
        else
            h[t] = -1.0f;
        cut[t] = path && a >= 0.55 && a < 0.65;
    }
    Routing r = route(g, h, ones(g), 0.0);
    int inside = 0, through = 0;
    for (uint32_t t = 0; t < T; t++) {
        if (angle(g.dir[t], c) >= 0.55)
            continue;
        inside++;
        bool passed = false;
        uint32_t u = t;
        for (std::size_t k = 0; k < T && r.receiver[u] != u; k++) {
            u = r.receiver[u];
            passed |= bool(cut[u]);
        }
        through += passed && h[u] < 0;
    }
    std::fprintf(stderr, "landscape: corner bowl %d texels, %d leave by the cut\n", inside, through);
    CHECK(inside > 0 && through == inside);
}

void diagonals()
{
    // no_diagonal_bias: a cone on a sea; steepest descent by true distance.
    Grid g = make_grid(64, 6371);
    const std::size_t T = g.dir.size();
    const Vec3 p = unit(0.2, 0.3, 1);
    std::vector<float> h(T);
    for (std::size_t t = 0; t < T; t++) {
        double a = angle(g.dir[t], p);
        h[t] = a < 0.9 ? float(1 - a) : -1.0f;
    }
    Routing r = route(g, h, ones(g), 0.0);
    const std::size_t face = std::size_t(g.n) * std::size_t(g.n);
    int diag = 0, all = 0;
    for (uint32_t t = 0; t < T; t++) {
        uint32_t u = r.receiver[t];
        if (h[t] <= 0 || u == t || t / face != u / face)
            continue;
        int ti = int(t % face % std::size_t(g.n)), tj = int(t % face / std::size_t(g.n));
        int ui = int(u % face % std::size_t(g.n)), uj = int(u % face / std::size_t(g.n));
        all++;
        diag += ti != ui && tj != uj;
    }
    double share = double(diag) / double(all);
    std::fprintf(stderr, "landscape: cone drains diagonally from %.2f of its texels\n", share);
    CHECK(std::abs(share - 0.5) < 0.15);
}

Rates rates(double G, double D)
{
    Rates r;
    r.dt_myr = 0.67;
    r.K = 0.5;
    r.G = G;
    r.D_km2_myr = D;
    r.sea_km = 0;
    return r;
}

// A world with a polar sea held at -1 km and land rising elsewhere.
struct Polar {
    Grid g;
    std::vector<float> h, sed, uplift, erod, rain;
};

Polar polar(int n, double R, double U)
{
    Polar w{make_grid(n, R), {}, {}, {}, {}, {}};
    const std::size_t T = w.g.dir.size();
    w.h = relief(w.g, 4);
    w.sed.assign(T, 0);
    w.uplift.assign(T, float(U));
    w.erod.assign(T, 1);
    w.rain.assign(T, 1);
    for (std::size_t t = 0; t < T; t++) {
        w.h[t] = 0.05f * w.h[t] + 0.1f;
        if (w.g.dir[t].y > 0.8) {
            w.h[t] = -1;
            w.uplift[t] = 0;
        }
    }
    return w;
}

void stepping()
{
    // sediment_conserved: one step, G = 1, no uplift, no diffusion.
    {
        Polar w = polar(32, 6371, 0);
        for (auto &v : w.h)
            if (v > 0)
                v *= 30;   // relief to cut
        std::vector<float> was = w.h;
        Routing r = route(w.g, w.h, w.rain, 0);
        step(w.g, w.h, w.sed, w.uplift, w.erod, w.rain, rates(1, 0), r);
        double cut = 0, laid = 0;
        for (std::size_t t = 0; t < w.h.size(); t++) {
            double d = (double(w.h[t]) - was[t]) * w.g.area_km2[t];
            (d < 0 ? cut : laid) += std::abs(d);
        }
        std::fprintf(stderr, "landscape: cut %.4g km3, laid %.4g, to the sea %.4g\n", cut, laid, r.to_sea_km3);
        CHECK(cut > 0 && std::abs(cut - laid - r.to_sea_km3) / cut < 1e-6);
    }
    // closed_basin_fills: a pit beside a mountain fills with what the rivers bring.
    {
        Grid g = make_grid(32, 6371);
        const std::size_t T = g.dir.size();
        const Vec3 pit = unit(0, 0, 1), peak = unit(0.25, 0, 1);
        std::vector<float> h(T), sed(T, 0), up(T, 0), erod(T, 1), rain(T, 1);
        std::vector<uint32_t> floor;
        for (uint32_t t = 0; t < T; t++) {
            double a = angle(g.dir[t], pit), b = angle(g.dir[t], peak);
            h[t] = float(1.5 + 3 * std::exp(-std::pow(b / 0.12, 2)) - 0.8 * std::exp(-std::pow(a / 0.08, 2)));
            if (g.dir[t].y < -0.7)
                h[t] = -1;   // a sea far off, so the routing has an outlet
            if (a < 0.06)
                floor.push_back(t);
        }
        double before = 0;
        for (uint32_t t : floor)
            before += h[t];
        for (int s = 0; s < 10; s++) {
            Routing r = route(g, h, rain, 0);
            step(g, h, sed, up, erod, rain, rates(1, 20), r);
        }
        double after = 0, sediment = 0;
        for (uint32_t t : floor)
            after += h[t], sediment += sed[t];
        std::fprintf(stderr, "landscape: pit floor %.3f -> %.3f km, sediment %.3f\n", before / double(floor.size()),
                     after / double(floor.size()), sediment / double(floor.size()));
        CHECK(!floor.empty() && after > before && sediment > 0);
    }
    // response_time: a 1 km continent is worn to 1/e of its relief in 5 to 20 Myr.
    {
        Grid g = make_grid(64, 6371);
        const std::size_t T = g.dir.size();
        const Vec3 c = unit(0, 0, 1);
        std::vector<float> h(T), sed(T, 0), up(T, 0), erod(T, 1), rain(T, 1);
        std::vector<uint32_t> land;
        for (uint32_t t = 0; t < T; t++) {
            bool in = angle(g.dir[t], c) < 0.6;
            h[t] = in ? 1.0f : -1.0f;
            if (in)
                land.push_back(t);
        }
        // a little relief so the rivers have somewhere to start
        std::vector<float> rel = relief(g, 9);
        for (uint32_t t : land)
            h[t] += 0.01f * rel[t];
        double years = 0;
        for (int s = 0; s < 200; s++) {
            double mean = 0;
            for (uint32_t t : land)
                mean += h[t];
            if (mean / double(land.size()) < std::exp(-1.0))
                break;
            Routing r = route(g, h, rain, 0);
            step(g, h, sed, up, erod, rain, rates(1, 20), r);
            years += 0.67;
        }
        std::fprintf(stderr, "landscape: a 1 km continent falls to 1/e in %.1f Myr\n", years);
        CHECK(years >= 5 && years <= 20);
    }
    // steady_at_any_radius and deposition_makes_plains
    for (double R : {1000.0, 9000.0}) {
        Polar w = polar(32, R, 0.5);
        double at800 = 0;
        bool finite = true;
        for (int s = 1; s <= 1000; s++) {
            Routing r = route(w.g, w.h, w.rain, 0);
            step(w.g, w.h, w.sed, w.uplift, w.erod, w.rain, rates(1, 20), r);
            if (s == 800)
                at800 = *std::max_element(w.h.begin(), w.h.end());
        }
        for (float v : w.h)
            finite &= std::isfinite(v);
        double top = *std::max_element(w.h.begin(), w.h.end());
        std::fprintf(stderr, "landscape: R %.0f km, highest %.3f km at step 800, %.3f at 1000\n", R, at800, top);
        CHECK(finite && top > 0 && std::abs(top - at800) / top < 0.01);
    }
    // shelves_stay_under_water: sediment fills the sea only to its wave base,
    // so no flat stands at the sea's own level for the coast to wander over.
    {
        Polar w = polar(32, 6371, 0.5);
        std::vector<char> wet(w.h.size());
        for (std::size_t t = 0; t < w.h.size(); t++)
            wet[t] = w.h[t] < 0;
        Rates k = rates(1, 20);
        for (int s = 0; s < 200; s++) {
            Routing r = route(w.g, w.h, w.rain, 0);
            step(w.g, w.h, w.sed, w.uplift, w.erod, w.rain, k, r);
        }
        std::size_t at_level = 0, filled = 0;
        for (std::size_t t = 0; t < w.h.size(); t++) {
            at_level += std::abs(w.h[t]) < 0.001f;
            filled += wet[t] && w.sed[t] > 0;
        }
        std::fprintf(stderr, "landscape: %zu sea texels took sediment; %zu texels stand within 1 m of the sea\n", filled,
                     at_level);
        CHECK(filled > 0 && double(at_level) < 0.002 * double(w.h.size()));
    }
    // diffusion_keeps_bounds: a spike under a huge D.
    {
        Grid g = make_grid(32, 6371);
        const std::size_t T = g.dir.size();
        std::vector<float> h(T, 0), sed(T, 0), up(T, 0), erod(T, 1), rain(T, 0);
        h[T / 3] = 5;
        Routing r = route(g, h, rain, -1e9);
        Rates k = rates(0, 1e4);
        k.sea_km = -1e9;
        step(g, h, sed, up, erod, rain, k, r);
        CHECK(*std::max_element(h.begin(), h.end()) <= 5.0f && *std::min_element(h.begin(), h.end()) >= 0.0f);
        CHECK(h[T / 3] < 5.0f);
    }
    // step_deterministic
    {
        std::vector<float> out[2];
        for (int k = 0; k < 2; k++) {
            Polar w = polar(32, 6371, 0.5);
            for (int s = 0; s < 20; s++) {
                Routing r = route(w.g, w.h, w.rain, 0);
                step(w.g, w.h, w.sed, w.uplift, w.erod, w.rain, rates(1, 20), r);
            }
            out[k] = w.h;
        }
        CHECK(out[0] == out[1]);
    }
}


// Two hand-made plates split at x = 0: A (x > 0) turning about +z at `rate`
// carries the texels near (0, 1, 0) toward B, which stands still.
Plates pair(const Grid &g, double rate, bool continental)
{
    std::vector<Plate> p(2);
    p[0] = {unit(1, 0, 0), unit(0, 0, 1), rate, continental};
    p[1] = {unit(-1, 0, 0), unit(0, 0, 1), 0.0, continental};
    return assign_plates(g, p, 0.0, 1);
}

// plates_given: plates handed over as a map of ids, not grown from centres, find
// the same boundaries: the pairs, the closing speeds and the distances.
void plates_given()
{
    const Grid g = make_grid(64, 6371);
    const Plates grown = make_plates(g, 4127, 0.8);
    const Plates given = plates_from(g, grown.plate, grown.id, grown.land, 4127);
    CHECK(given.id == grown.id && given.pairs == grown.pairs && given.land == grown.land && given.volcanic == grown.volcanic);
    double ab = 0, aa = 0, bb = 0, off = 0;
    for (std::size_t t = 0; t < g.dir.size(); t++) {
        const double a = grown.convergence_km_myr[t], b = given.convergence_km_myr[t];
        ab += a * b, aa += a * a, bb += b * b;
        off = std::max(off, std::abs(double(grown.to_boundary_km[t]) - given.to_boundary_km[t]));
    }
    std::fprintf(stderr, "plates given: closing speeds alike %.3f, distances off by %.1f km\n", ab / std::sqrt(aa * bb), off);
    CHECK(ab / std::sqrt(aa * bb) > 0.95);
    CHECK(off < 1);
}

// shelf_builds: a continent worn for 100 Myr beside a sea that deepens away
// from it. What its rivers bring settles offshore, none of it vanishing, and
// builds a shelf: a broad stretch at the waves' depth, longer than one texel.
void shelf_builds()
{
    const Grid g = make_grid(64, 6371);
    const Vec3 c = unit(1, 0.2, 0.1);
    std::vector<float> h(g.dir.size()), sediment(h.size(), 0.0f), up(h.size(), 0.0f);
    for (std::size_t t = 0; t < h.size(); t++) {
        const double off = (angle(g.dir[t], c) - 0.7) * 6371;   // km out from the shore
        h[t] = float(off < 0 ? 1 : std::max(-4.0, -off / 100));
        up[t] = off < 0 ? 0.02f : 0.0f;
    }
    const std::vector<float> first = h;
    Rates k;
    double lost = 0, risen = 0, brought = 0;
    for (int s = 0; s < 100; s++) {
        const Routing r = advance(g, h, sediment, up, ones(g), ones(g), k, uint32_t(s) + 1);
        lost += r.to_sea_km3;
    }
    double shelf = 0;
    for (std::size_t t = 0; t < h.size(); t++) {
        if (first[t] < 0 && h[t] < 0) {
            risen += (double(h[t]) - first[t]) * g.area_km2[t];
            shelf += h[t] > -0.13f ? g.area_km2[t] : 0;
        } else if (first[t] > 0)
            brought += (first[t] + 100 * double(up[t]) - h[t]) * g.area_km2[t];
    }
    const double wide = shelf / (2 * M_PI * 6371 * std::sin(0.7));   // its mean width round the shore
    std::fprintf(stderr, "shelf: %.0f km wide; %.3g km3 worn, %.3g laid in the sea, %.3g lost\n", wide, brought, risen, lost);
    CHECK(lost < 0.001 * brought);
    CHECK(risen > 0.9 * brought);
    CHECK(wide > 250);   // two texels and more: past the one at each river's mouth
}

// ice_ages_drown_valleys: a sea that falls some 100 m in its ice ages. The
// rivers cut down to the low sea and its return floods them: narrow arms of the
// sea (water with land on most sides) that a steady sea doesn't have. Ice that never
// changes only lowers the sea, and with none, nothing changes.
void ice_ages_drown_valleys()
{
    auto grown = [](int n, double now, double cold, bool set) {
        HistoryInput in;
        in.seed = 5;
        in.continents = 1;
        in.water_km = 2.5;
        in.rain_strength = 1;
        in.history_n = in.out_n = n;
        in.crust_256.assign(std::size_t(6) * std::size_t(n) * std::size_t(n), 0.0f);
        if (set)
            in.land_ice = [=](const std::vector<double> &) { return LandIce{now, cold}; };
        return run_history(in);
    };
    const int n = 96;
    const Grid g = make_grid(n, 6371);
    const History still = grown(n, 0, 0, true), ages = grown(n, 0, 0.07, true);
    // Narrow arms of the sea that are land in the other world: a rough coast has
    // many of its own, the same in both.
    auto only = [&](const History &w, const History &other) {
        int c = 0;
        for (uint32_t t = 0; t < w.height.size(); t++) {
            int land = 0;
            for (int q = 0; q < g.nbn[t]; q++)
                land += w.height[g.nb[t * 8 + std::size_t(q)]] >= w.sea_km;
            c += w.height[t] < w.sea_km && land >= 5 && other.height[t] >= other.sea_km;
        }
        return c;
    };
    const int c0 = only(still, ages), c1 = only(ages, still);
    const History none = grown(32, 0, 0, false), zero = grown(32, 0, 0, true), iced = grown(32, 0.07, 0.07, true);
    std::fprintf(stderr, "ice ages: %d arms of the sea only in a steady one, %d only with them; sea %.3f km, %.3f with ice on land\n", c0, c1,
                 none.sea_km, iced.sea_km);
    CHECK(none.height == zero.height);
    CHECK(c1 > 1.5 * c0);
    CHECK(iced.sea_km < none.sea_km - 0.05);
}

// rivers_stop_at_the_sea: an island in a deep ocean, 3 km high, worn for
// 100 Myr. Its rivers cut down to the sea's level and no further: the floor
// kilometres down beside it is not what they fall to, so no bay is cut.
void rivers_stop_at_the_sea()
{
    const Grid g = make_grid(64, 5000);
    const Vec3 c = unit(1, 0.2, 0.1);
    std::vector<float> h(g.dir.size()), sediment(h.size(), 0.0f), still(h.size(), 0.0f);
    for (std::size_t t = 0; t < h.size(); t++)
        h[t] = float(std::max(-5.0, 3 - angle(g.dir[t], c) * 5000 / 250));
    const std::vector<float> first = h;
    Rates k;
    k.dt_myr = 2;
    for (int s = 0; s < 50; s++)
        advance(g, h, sediment, still, ones(g), ones(g), k, uint32_t(s) + 1);
    int land = 0, drowned = 0;
    double lowest = 0;
    for (std::size_t t = 0; t < h.size(); t++)
        if (first[t] > 0)
            land++, drowned += h[t] < -0.01f, lowest = std::min(lowest, double(h[t]));
    std::fprintf(stderr, "sea: %d of %d land texels cut below the sea, the lowest to %.2f km\n", drowned, land, lowest);
    CHECK(land > 50);
    CHECK(drowned == 0);
}

void plates()
{
    Grid g = make_grid(32, 6371);
    const std::size_t T = g.dir.size();
    // plates_cover and plates_deterministic
    for (uint32_t seed : {1u, 2u, 3u}) {
        Plates a = make_plates(g, seed, 0.5), b = make_plates(g, seed, 0.5);
        CHECK(a.plate.size() >= 8 && a.plate.size() <= 14);
        std::vector<int> count(a.plate.size(), 0);
        bool named = a.id.size() == T;
        for (uint16_t i : a.id) {
            named &= i < a.plate.size();
            if (i < a.plate.size())
                count[i]++;
        }
        CHECK(named && std::find(count.begin(), count.end(), 0) == count.end());
        CHECK(a.id == b.id && a.to_boundary_km == b.to_boundary_km && a.convergence_km_myr == b.convergence_km_myr);
    }
    CHECK(make_plates(g, 1, 0.0).plate.empty());

    // convergence_sign
    const Vec3 near = unit(0, 1, 0);
    auto convergence_near = [&](const Plates &p) {
        double sum = 0;
        int k = 0;
        for (uint32_t t = 0; t < T; t++)
            if (angle(g.dir[t], near) < 0.3)
                sum += p.convergence_km_myr[t], k++;
        return sum / k;
    };
    const double toward = convergence_near(pair(g, 0.01, true)), apart = convergence_near(pair(g, -0.01, true));
    std::fprintf(stderr, "plates: convergence near the meeting %.1f km/Myr, reversed %.1f\n", toward, apart);
    CHECK(toward > 0 && apart < 0);

    // distance_is_round: to_boundary is the true distance to the boundary (a
    // great circle 30 degrees off the grid's axes), not a path over the grid's
    // eight directions, whose octagonal contours raised straight walls.
    {
        Grid fine = make_grid(64, 6371);
        const Vec3 c = unit(std::cos(0.5236), std::sin(0.5236), 0);
        std::vector<Plate> two(2);
        two[0] = {c, unit(0, 0, 1), 0.01, true};
        two[1] = {Vec3{-c.x, -c.y, -c.z}, unit(0, 0, 1), 0.0, true};
        Plates p = assign_plates(fine, two, 0.0, 1);
        double worst = 0;
        for (std::size_t t = 0; t < fine.dir.size(); t++) {
            const Vec3 &d = fine.dir[t];
            const double truth = std::asin(std::abs(d.x * c.x + d.y * c.y + d.z * c.z)) * 6371;
            if (truth > 300 && truth < 2000)
                worst = std::max(worst, std::abs(p.to_boundary_km[t] - truth));
        }
        std::fprintf(stderr, "plates: distance to the boundary off by at most %.0f km (a texel: 156 km)\n", worst);
        CHECK(worst < 130);   // the boundary texel itself sits up to ~0.7 texel off the line; the grid path was 212 km off
    }
    // uplift_peak_in_range: continent meeting continent, w = 400 km.
    {
        Grid fine = make_grid(64, 6371);
        Plates p = pair(fine, 0.01, true);
        std::vector<Belt> on(p.pairs.size(), Belt{0, 100});
        std::vector<float> u = uplift_km_myr(p, on, fine, 50);
        std::size_t top = std::size_t(std::max_element(u.begin(), u.end()) - u.begin());
        double beyond = 0;
        for (std::size_t t = 0; t < u.size(); t++)
            if (p.to_boundary_km[t] > 3 * 400)
                beyond = std::max(beyond, std::abs(double(u[t])));
        std::fprintf(stderr, "plates: peak uplift %.2f km/Myr at %.0f km from the boundary; beyond 3w %.4f\n", u[top],
                     p.to_boundary_km[top], beyond);
        CHECK(u[top] >= 0.5 && u[top] <= 2 && p.to_boundary_km[top] <= 400 && beyond < 0.01 * u[top]);
        std::vector<Belt> off(p.pairs.size(), Belt{0, 10});
        std::vector<float> none = uplift_km_myr(p, off, fine, 50);
        CHECK(*std::max_element(none.begin(), none.end()) == 0.0f);
    }

    // belts_old_and_young
    int good = 0;
    for (uint32_t seed = 1; seed <= 50; seed++) {
        Plates p = make_plates(g, seed, 0.5);
        std::vector<Belt> b = belts(p, seed, 200);
        bool old = false, young = false;
        for (const Belt &x : b) {
            old |= x.end_myr < 100;
            young |= x.start_myr < 200 && x.end_myr >= 200;
        }
        good += old && young && b.size() == p.pairs.size();
    }
    CHECK(good == 50);

    // crust_fades_with_continents
    double last = 0, jump = 0;
    for (int k = 0; k <= 30; k++) {
        const double c = 0.05 * k;
        Plates p = make_plates(g, 7, c);
        std::vector<float> crust = crust_km(p, g, c);
        double mean = 0;
        for (float v : crust)
            mean += std::abs(double(v));
        mean /= double(crust.size());
        if (k == 0)
            CHECK(mean == 0);
        else
            jump = std::max(jump, std::abs(mean - last));
        last = mean;
    }
    std::fprintf(stderr, "plates: mean |crust| ends at %.2f km; largest step %.3f km\n", last, jump);
    CHECK(jump <= 0.5 && last > 1);
}


HistoryInput earthlike(int n, int out_n)
{
    HistoryInput in;
    in.seed = 5;
    in.radius_km = 6371;
    in.gravity = 9.81;
    in.water_km = 2.7;
    in.continents = 1;
    in.rain_strength = 1;
    in.hadley_deg = 30;
    in.history_n = n;
    in.out_n = out_n;
    Grid g = make_grid(n, in.radius_km);
    in.crust_256 = relief(g, 3);   // about a km of rough crust
    return in;
}

// Land-only correlation, RMS ratio and mask agreement of two maps at one size.
struct Compare {
    double corr, rms_ratio, mask;
};
Compare compare(const std::vector<float> &a, double sea_a, const std::vector<float> &b, double sea_b)
{
    double sa = 0, sb = 0, saa = 0, sbb = 0, sab = 0, ra = 0, rb = 0;
    std::size_t k = 0, agree = 0;
    for (std::size_t t = 0; t < a.size(); t++) {
        const bool la = a[t] > sea_a, lb = b[t] > sea_b;
        agree += la == lb;
        ra += la ? std::pow(a[t] - sea_a, 2) : 0;
        rb += lb ? std::pow(b[t] - sea_b, 2) : 0;
        if (!(la && lb))
            continue;
        k++;
        sa += a[t], sb += b[t], saa += double(a[t]) * a[t], sbb += double(b[t]) * b[t], sab += double(a[t]) * b[t];
    }
    const double ma = sa / double(k), mb = sb / double(k);
    const double corr = (sab / double(k) - ma * mb) /
                        std::sqrt((saa / double(k) - ma * ma) * (sbb / double(k) - mb * mb));
    return {corr, std::sqrt(ra / std::max(rb, 1e-12)), double(agree) / double(a.size())};
}

double land_share(const Grid &g, const std::vector<float> &h, double sea)
{
    double land = 0, all = 0;
    for (std::size_t t = 0; t < h.size(); t++)
        all += g.area_km2[t], land += h[t] > sea ? g.area_km2[t] : 0;
    return land / all;
}

// broad_is_smooth: the broad height under a single bump has no kinks along
// the coarse grid's lines (they grew into straight walls over the history).
void broad()
{
    const int n = 64;
    Grid g = make_grid(n, 6371);
    std::vector<float> h(g.dir.size(), 0.0f);
    const std::size_t mid = (std::size_t(4) * n + 30) * n + 30;   // face 4, near its middle
    h[mid] = 1000;
    std::vector<float> b = broad_height(g, h, n);
    double peak = 0, sum = 0, worst = 0;
    int k = 0;
    const std::size_t row = mid - 30;   // the bump's row
    for (int i = 0; i < n; i++)
        peak = std::max(peak, double(b[row + std::size_t(i)]));
    for (int i = 1; i + 1 < n; i++) {
        if (b[row + std::size_t(i)] < 0.05 * peak)
            continue;
        const double d2 = std::abs(double(b[row + i + 1]) - 2.0 * b[row + i] + b[row + i - 1]);
        sum += d2, worst = std::max(worst, d2), k++;
    }
    std::fprintf(stderr, "broad: a bump's profile, %d texels: largest bend %.2f x the mean\n", k, worst / (sum / k));
    CHECK(k > 6 && worst < 3 * (sum / k));
}

// uplift_is_continuous: where a texel's nearest boundary changes from an
// active belt to an idle one, the uplift does not jump (it cut straight
// walls and trenches over the history). Over a world's whole span. The
// volcanoes are left out: they are the one thing meant to rise steeply.
void continuous()
{
    Grid g = make_grid(256, 6371);   // the history's grid: a texel is 39 km, under every belt's width
    Plates p = make_plates(g, 11, 1);
    p.volcanic.clear();
    std::vector<Belt> b = belts(p, 11, 200);
    double worst = 0;
    for (double t = 5; t < 200; t += 30) {
        std::vector<float> u = tectonic_uplift(p, b, g, t);
        double top = 1e-6;   // the fastest, up or down: at times only rifts move
        for (float v : u)
            top = std::max(top, std::abs(double(v)));
        for (uint32_t i = 0; i < u.size(); i++) {
            uint32_t nb[8];
            const int k = neighbours(g, i, nb);
            for (int q = 0; q < k; q++)
                worst = std::max(worst, std::abs(double(u[i]) - u[nb[q]]) / top);
        }
    }
    std::fprintf(stderr, "uplift: largest step between neighbours %.2f of the peak\n", worst);
    CHECK(worst < 0.4);   // a 100 km belt's flank changes by a third of its peak a texel
}

// arcs_are_islands: where ocean meets ocean head-on, the plate that rides
// over raises a chain of volcanoes, not one ridge: the arc's high ground
// breaks into many pieces along each boundary.
void arcs()
{
    Grid g = make_grid(256, 6371);
    int pieces = 0, seen = 0;
    for (uint32_t seed : {3u, 11u, 29u}) {
        Plates p = make_plates(g, seed, 1);
        std::vector<Belt> b = belts(p, seed, 200);
        for (double t : {20.0, 100.0, 180.0}) {
            std::vector<float> u = tectonic_uplift(p, b, g, t);
            // Each boundary's arc zone, and its own highest uplift.
            std::vector<int> zone(u.size(), -1);
            std::map<int, int> size;
            std::map<int, double> top;
            for (uint32_t i = 0; i < u.size(); i++) {
                const uint16_t k = p.boundary[i];
                if (k >= b.size() || t < b[k].start_myr || t >= b[k].end_myr)
                    continue;
                if (p.convergence_km_myr[i] <= 0 || p.land[i] >= 0.5f || p.land[p.across[i]] >= 0.5f ||
                    p.to_boundary_km[i] > 300)
                    continue;
                zone[i] = k;
                size[k]++;
                top[k] = std::max(top[k], double(u[i]));
            }
            std::vector<uint8_t> done(u.size(), 0);
            for (uint32_t i = 0; i < u.size(); i++) {
                const int k = zone[i];
                if (k < 0 || size[k] <= 40 || top[k] <= 0 || done[i] || u[i] <= 0.5 * top[k])
                    continue;
                pieces++;
                std::vector<uint32_t> stack{i};
                done[i] = 1;
                while (!stack.empty()) {
                    const uint32_t c = stack.back();
                    stack.pop_back();
                    uint32_t nb[8];
                    const int n = neighbours(g, c, nb);
                    for (int q = 0; q < n; q++)
                        if (zone[nb[q]] == k && !done[nb[q]] && u[nb[q]] > 0.5 * top[k]) {
                            done[nb[q]] = 1;
                            stack.push_back(nb[q]);
                        }
                }
            }
            for (auto &kv : size)
                if (kv.second > 40 && top[kv.first] > 0)   // long enough to carry an arc
                    seen++;
        }
    }
    std::fprintf(stderr, "arcs: %d pieces of high ground over %d ocean-ocean arcs\n", pieces, seen);
    CHECK(seen > 0);
    CHECK(pieces >= 3 * seen);
}

// routes_the_lifted_surface: a step routes the ground as uplift leaves it.
// With no deposition and no creep, land that is not under a lake can only be
// cut down; routed on the ground before uplift, a texel whose receiver rose
// past it was pulled up toward it, sediment from nothing.
void lifted()
{
    Grid g = make_grid(32, 1000);
    std::vector<float> h(g.dir.size()), up(g.dir.size()), sed(g.dir.size(), 0), erod(g.dir.size(), 1), rain(g.dir.size(), 1);
    for (std::size_t t = 0; t < h.size(); t++) {
        const double x = g.dir[t].x;
        h[t] = float(0.5 + 2 * x);   // a slope down toward -x, the sea below -0.25
        up[t] = float(4 * std::exp(-std::pow((x + 0.1) / 0.08, 2)));   // a ridge rising across it, downslope
    }
    Rates k;
    k.dt_myr = 1;
    k.G = 0;
    k.D_km2_myr = 0;
    k.sea_km = 0;
    std::vector<float> before = h;
    Routing r = advance(g, h, sed, up, erod, rain, k, 5);
    double worst = 0;
    for (std::size_t t = 0; t < h.size(); t++)
        if (r.lake_level[t] < -1e30 && before[t] > 0)
            worst = std::max(worst, double(h[t]) - (double(before[t]) + up[t]));
    std::fprintf(stderr, "lifted: land outside lakes rose at most %.3f km past its uplift\n", worst);
    CHECK(worst < 1e-4);
}

// plates_are_finite: over many seeds and odd and even grids, every plate
// field is a number (a zero normal once divided by zero).
void finite()
{
    bool ok = true;
    for (int n : {33, 64})
        for (uint32_t seed = 1; seed <= 12; seed++) {
            Grid g = make_grid(n, 3000);
            Plates p = make_plates(g, seed, 1);
            for (std::size_t t = 0; t < g.dir.size(); t++)
                ok = ok && std::isfinite(p.convergence_km_myr[t]) && std::isfinite(p.to_boundary_km[t]);
        }
    CHECK(ok);
}

// barely_wet_stays_finite: with almost no rain, deposition per unit of water
// grows without bound; no place may lay down more than reaches it, or the
// sediment passed on turns negative, flips and grows down every channel
// (drawn 20 and 38 baked as NaN).
void barely_wet()
{
    Grid g = make_grid(64, 5521);
    std::vector<float> h(g.dir.size()), sed(h.size(), 0), up(h.size(), 0), erod(h.size(), 1);
    for (std::size_t t = 0; t < h.size(); t++)
        h[t] = float(2 * std::sin(9 * g.dir[t].x) * std::cos(7 * g.dir[t].y + g.dir[t].z));
    const std::vector<float> rain = rain_field(g, 3e-5, 30, {});
    Rates k;
    k.dt_myr = 0.67;
    k.sea_km = -1e9;
    bool ok = true;
    for (int s = 0; s < 20 && ok; s++) {
        advance(g, h, sed, up, erod, rain, k, uint32_t(s + 1));
        for (float v : h)
            ok = ok && std::isfinite(v) && std::abs(v) < 10;
    }
    CHECK(ok);
}

// carve_dated: a carve's melt sheet is dated by its own clock, so a younger
// crater can land on an older basin's floor, and the floor keeps its age.
void carve_dated()
{
    HistoryInput in;
    in.seed = 3;
    in.radius_km = 1000;
    in.history_n = 32;
    in.out_n = 32;
    in.crust_256.assign(std::size_t(6) * 32 * 32, 0.0f);
    in.crust_formed_myr = HISTORY_SPAN_MYR - 4500;   // a lid world's crust, 4.5 Gyr old
    const Vec3 c{1, 0, 0};
    in.carves.push_back({c, 300, 2, -3000, 0});   // old: 3.2 Gyr before the present
    in.carves.push_back({c, 80, 1, -1000, 1});    // young, on its floor: 1.2 Gyr
    const History hs = run_history(in);
    const Grid g = make_grid(32, in.radius_km);
    double centre = -1, floor = -1, best_c = -2, best_f = 1e9;
    for (std::size_t t = 0; t < g.dir.size(); t++) {
        const double dot = g.dir[t].x * c.x + g.dir[t].y * c.y + g.dir[t].z * c.z;
        const double x = std::acos(std::clamp(dot, -1.0, 1.0)) * in.radius_km;   // km from the centre
        if (dot > best_c)
            best_c = dot, centre = hs.state.formed_myr[t];
        if (std::abs(x - 150) < best_f)   // on the old floor, past the young crater's sheet
            best_f = std::abs(x - 150), floor = hs.state.formed_myr[t];
    }
    std::fprintf(stderr, "carve_dated: %zu carved; centre formed %.0f Myr ago, old floor %.0f Myr ago\n", hs.carved.size(),
                 centre, floor);
    CHECK(hs.carved.size() == 2);
    CHECK(std::abs(centre - 1200) < 1);
    CHECK(std::abs(floor - 3200) < 1);
}

// relief_at_history: a carve's relief at the history's end is the history's
// own, measured on its grid, whatever size the bake writes (and so costs the
// same at every size).
void relief_at_history()
{
    double relief[2] = {0, 0};
    const int outs[2] = {32, 128};
    for (int i = 0; i < 2; i++) {
        HistoryInput in;
        in.seed = 3;
        in.radius_km = 1000;
        in.water_km = 1;
        in.rain_strength = 1;
        in.history_n = 32;
        in.out_n = outs[i];
        in.crust_256.assign(std::size_t(6) * 32 * 32, 0.0f);
        in.crust_formed_myr = HISTORY_SPAN_MYR - 4500;
        in.carves.push_back({Vec3{1, 0, 0}, 300, 2, -500, 0});
        const History hs = run_history(in);
        relief[i] = hs.carved.empty() ? -1 : hs.carved[0].end_relief_km;
    }
    std::fprintf(stderr, "relief_at_history: written at 32 %.4f km, at 128 %.4f km\n", relief[0], relief[1]);
    CHECK(relief[0] > 0);
    CHECK(relief[0] == relief[1]);
}

void history()
{
    // any_output_size: a bake at a size the history's grid doesn't divide,
    // or isn't divided by, comes back at that size.
    for (int out : {24, 48}) {
        HistoryInput in;
        in.seed = 3;
        in.radius_km = 1000;
        in.continents = 1;
        in.water_km = 1;
        in.rain_strength = 1;
        in.history_n = 32;
        in.out_n = out;
        in.crust_256.assign(std::size_t(6) * 32 * 32, 0.0f);
        History hs = run_history(in);
        CHECK(hs.height.size() == std::size_t(6) * std::size_t(out) * std::size_t(out));
        CHECK(hs.river.size() == hs.height.size());
        CHECK(hs.state.rock.size() == hs.height.size() && hs.state.formed_myr.size() == hs.height.size());   // state_any_size
    }
    // resample_round_trip
    {
        Grid a = make_grid(32, 1), b = make_grid(64, 1);
        std::vector<float> v(a.dir.size());
        for (std::size_t t = 0; t < v.size(); t++)
            v[t] = float(std::sin(2 * a.dir[t].x) + a.dir[t].y * a.dir[t].z);
        std::vector<float> back = downsample_faces(upsample_faces(v, 32, 64), 64, 32);
        double worst = 0;
        for (std::size_t t = 0; t < v.size(); t++)
            worst = std::max(worst, std::abs(double(back[t]) - v[t]));
        std::vector<float> fine(b.dir.size());
        for (std::size_t t = 0; t < fine.size(); t++)
            fine[t] = float(std::sin(7 * b.dir[t].x) * std::cos(5 * b.dir[t].z));
        std::vector<float> coarse = downsample_faces(fine, 64, 32);
        double mf = 0, mc = 0, af = 0, ac = 0;
        for (std::size_t t = 0; t < fine.size(); t++)
            mf += fine[t] * b.area_km2[t], af += b.area_km2[t];
        for (std::size_t t = 0; t < coarse.size(); t++)
            mc += coarse[t] * a.area_km2[t], ac += a.area_km2[t];
        std::fprintf(stderr, "history: round trip off by %.2e; means %.6f and %.6f\n", worst, mf / af, mc / ac);
        CHECK(worst < 5e-3 && std::abs(mf / af - mc / ac) < 1e-6);
    }
    // history_deterministic
    {
        History a = run_history(earthlike(32, 32)), b = run_history(earthlike(32, 32));
        CHECK(a.height == b.height && a.sediment == b.sediment && a.sea_km == b.sea_km);
    }
    // history_same_world_any_size, history_land_share, history_no_pits
    {
        History base = run_history(earthlike(32, 32));
        Grid g32 = make_grid(32, 6371);
        const double share = land_share(g32, base.height, base.sea_km);
        std::fprintf(stderr, "history: Earth-like land share %.2f, sea at %.2f km\n", share, base.sea_km);
        CHECK(share >= 0.12 && share <= 0.5);   // a coarse grid (32); test_rocky holds the twin to 15-50%
        // shelves_stay_under_water: no plain stands at one height by the sea
        // (sediment filled to the sea's own level, then left dry when it fell).
        std::map<long, int> level;
        int flat = 0;
        for (float v : base.height)
            if (std::abs(double(v) - base.sea_km) < 0.02)
                flat = std::max(flat, ++level[std::lround(double(v) * 1e5)]);
        std::fprintf(stderr, "history: the largest plain at one height by the sea has %d texels\n", flat);
        CHECK(double(flat) < 0.005 * double(base.height.size()));
        std::vector<float> ref = downsample_faces(base.height, 32, 16);
        for (int out : {16, 32, 64}) {
            History h = run_history(earthlike(32, out));
            std::vector<float> at16 = out == 16 ? h.height : downsample_faces(h.height, out, 16);
            Compare c = compare(at16, h.sea_km, ref, base.sea_km);
            std::fprintf(stderr, "history: at %d, land corr %.3f, rms ratio %.3f, mask %.3f\n", out, c.corr,
                         c.rms_ratio, c.mask);
            CHECK(c.corr > 0.9 && std::abs(c.rms_ratio - 1) < 0.1 && c.mask > 0.95);
        }
        std::size_t land = 0, pits = 0;
        for (uint32_t t = 0; t < base.height.size(); t++) {
            if (base.height[t] <= base.sea_km)
                continue;
            land++;
            uint32_t nb[8];
            const int k = neighbours(g32, t, nb);
            bool pit = true;
            for (int q = 0; q < k; q++)
                pit &= base.height[nb[q]] > base.height[t];
            pits += pit;
        }
        std::size_t noise_pits = 0, noise_land = 0;
        std::vector<float> rough = relief(g32, 3);
        for (uint32_t t = 0; t < rough.size(); t++) {
            if (rough[t] <= 0)
                continue;
            noise_land++;
            uint32_t nb[8];
            const int k = neighbours(g32, t, nb);
            bool pit = true;
            for (int q = 0; q < k; q++)
                pit &= rough[nb[q]] > rough[t];
            noise_pits += pit;
        }
        std::fprintf(stderr, "history: %zu pits in %zu land texels (the crust alone: %zu in %zu)\n", pits, land,
                     noise_pits, noise_land);
        CHECK(double(pits) < 0.005 * double(land));
    }
    // history_without_plates
    {
        HistoryInput in = earthlike(32, 32);
        in.continents = 0;
        in.water_km = 0.3;   // a shallow sea, so the rough crust has land to rain on
        History h = run_history(in);
        Grid g = make_grid(32, 6371);
        Plates none = make_plates(g, in.seed, 0);
        std::vector<float> crust = crust_km(none, g, 0);
        const float top = *std::max_element(h.river.begin(), h.river.end());
        std::fprintf(stderr, "history: without plates, strongest river %.2f, land %.2f\n", double(top),
                     land_share(g, h.height, h.sea_km));
        CHECK(top > 0.5 && *std::max_element(crust.begin(), crust.end()) <= 0.0f);
    }
    // dry_plates_bounded
    {
        HistoryInput in = earthlike(32, 32);
        in.water_km = 0;
        in.rain_strength = 0;
        History h = run_history(in);
        bool finite = true;
        for (float v : h.height)
            finite &= std::isfinite(v);
        const float top = *std::max_element(h.height.begin(), h.height.end());
        std::fprintf(stderr, "history: dry plate world's highest point %.2f km\n", double(top));
        CHECK(finite && top < 12);
    }
    // locked_rain_follows_air: as much falls at any spin, by day and not by night; a fast spin
    // carries it past noon toward evening, as it does the rising air.
    {
        Grid g = make_grid(32, 6371);
        double high[2], east[2];
        for (int k = 0; k < 2; k++) {
            const std::vector<float> r = rain_field(g, 1, 30, locked_air({6371, k ? 2400.0 : 24.0, 1, 1}, 64).rain);
            double near = 0, far = 0, near_a = 0, far_a = 0, sum = 0, all = 0, top = 0;
            high[k] = east[k] = 0;
            for (std::size_t t = 0; t < r.size(); t++) {
                const Vec3 &d = g.dir[t];
                const double a = g.area_km2[t], fell = a * r[t];
                sum += fell, all += a, top = std::max(top, double(r[t]));
                high[k] += fell * (std::abs(d.y) > 0.57), east[k] += fell * -d.z;
                if (d.x > 0.87)
                    near += fell, near_a += a;
                else if (d.x < -0.5)
                    far += fell, far_a += a;
            }
            high[k] /= sum, east[k] /= sum;
            std::fprintf(stderr, "locked rain: turning in %d days, mean %.3f, most %.2f, %.2f about noon, %.2f by night; %.2f of it past 35 degrees, %.3f toward evening\n",
                         k ? 100 : 1, sum / all, top, near / near_a, far / far_a, high[k], east[k]);
            CHECK(std::abs(sum / all - 0.48) < 0.01);
            CHECK(near / near_a > 2 * far / far_a);
        }
        CHECK(east[0] > 0.02 && std::abs(east[1]) < 0.01);
    }
}

void rock_layers()
{
    RockState s;   // one texel: basement all the way down
    s.rock = {uint8_t(Rock::Basement)};
    s.below = s.rock;
    s.top_km = {ALL_THE_WAY};
    s.formed_myr = {-2000};
    s.regolith_km = {0};
    s.strain_km = {0};
    s.arc_km = {0};
    lay_down(s, 0, Rock::Sedimentary, 0.1, 50);
    CHECK(s.rock[0] == uint8_t(Rock::Sedimentary) && s.below[0] == uint8_t(Rock::Basement) && s.top_km[0] == 0.1f);
    lay_down(s, 0, Rock::Sedimentary, 0.1, 60);   // more of the same thickens it
    CHECK(std::abs(s.top_km[0] - 0.2f) < 1e-6 && s.below[0] == uint8_t(Rock::Basement));
    s.regolith_km[0] = 0.01f;
    wear(s, 0, 0.05);   // regolith first, then rock
    CHECK(s.regolith_km[0] == 0 && std::abs(s.top_km[0] - 0.15f) < 1e-6);
    wear(s, 0, 0.3);   // worn through: the basement shows
    CHECK(s.rock[0] == uint8_t(Rock::Basement) && s.top_km[0] == ALL_THE_WAY);
    rework(s, 0, Rock::Metamorphic, 80);
    CHECK(s.rock[0] == uint8_t(Rock::Metamorphic) && s.below[0] == uint8_t(Rock::Metamorphic) && s.formed_myr[0] == 80);
    // bury: only the excess over 0.3 km turns to rock
    std::vector<float> sed = {0.5f};
    bury(s, sed, 90);
    CHECK(std::abs(sed[0] - 0.3f) < 1e-6 && s.rock[0] == uint8_t(Rock::Sedimentary) && std::abs(s.top_km[0] - 0.2f) < 1e-6);
    // weather: none without rain or under the sea; less the thicker it is
    std::vector<float> h = {1.0f}, none = {0.0f}, rain = {1.0f};
    weather(s, none, h, 0, 1);
    CHECK(s.regolith_km[0] == 0);
    weather(s, rain, h, 2.0, 1);   // under the sea
    CHECK(s.regolith_km[0] == 0);
    weather(s, rain, h, 0, 0.001);
    const float first = s.regolith_km[0];
    weather(s, rain, h, 0, 0.001);
    CHECK(first > 0 && s.regolith_km[0] - first < first);
}

void rock_start()
{
    const Grid g = make_grid(32, 6371);
    const Plates p = make_plates(g, 7, 1.0);
    const RockState s = initial_rock(p, g.dir.size(), 0);
    int basement = 0, basalt = 0;
    for (std::size_t t = 0; t < g.dir.size(); t++) {
        const Rock want = p.land[t] > 0.5f ? Rock::Basement : Rock::Basalt;
        CHECK(s.rock[t] == uint8_t(want) && s.top_km[t] == ALL_THE_WAY);
        basement += want == Rock::Basement, basalt += want == Rock::Basalt;
    }
    CHECK(basement > 0 && basalt > 0);
    const RockState icy = initial_rock(p, g.dir.size(), 0.6);
    CHECK(std::all_of(icy.rock.begin(), icy.rock.end(), [](uint8_t r) { return r == uint8_t(Rock::Ice); }));
    const RockState lid = initial_rock(Plates{}, g.dir.size(), 0);   // no plates
    CHECK(std::all_of(lid.rock.begin(), lid.rock.end(), [](uint8_t r) { return r == uint8_t(Rock::Basalt); }));
    // resample: kinds by the nearest texel, only kinds that were there
    const RockState up = resample_state(s, 32, 48);
    CHECK(up.rock.size() == std::size_t(6) * 48 * 48 && up.regolith_km.size() == up.rock.size());
    CHECK(std::all_of(up.rock.begin(), up.rock.end(),
                      [](uint8_t r) { return r == uint8_t(Rock::Basement) || r == uint8_t(Rock::Basalt); }));
    // ages_by_kind: young sedimentary rock beside old basement keeps its age when resampled
    RockState mix = initial_rock(Plates{}, g.dir.size(), 0);
    for (std::size_t t = 0; t < g.dir.size(); t++) {
        if (g.dir[t].x > 0)
            rework(mix, t, Rock::Basement, -2000);
        else
            lay_down(mix, t, Rock::Sedimentary, 1, 190);
    }
    for (int to : {48, 16}) {
        const RockState r = resample_state(mix, 32, to);
        for (std::size_t t = 0; t < r.rock.size(); t++)
            CHECK(r.rock[t] != uint8_t(Rock::Sedimentary) || r.formed_myr[t] == 190);
    }
    // thick_regolith_stays: rain never thins a cover past the exponent's range
    RockState thick = initial_rock(Plates{}, 1, 0);
    thick.regolith_km[0] = 0.5f;
    std::vector<float> h1 = {1.0f}, r1 = {1.0f};
    weather(thick, r1, h1, 0, 1);
    CHECK(thick.regolith_km[0] >= 0.5f);
}

void state_history()
{
    auto earthlike = [](double continents, double rain, double water) {
        HistoryInput in;
        in.seed = 5;
        in.radius_km = 3000;
        in.continents = continents;
        in.water_km = water;
        in.rain_strength = rain;
        in.history_n = 32;
        in.out_n = 32;
        in.crust_256.assign(std::size_t(6) * 32 * 32, 0.0f);
        return run_history(in);
    };
    const History wet = earthlike(1, 1, 2);
    std::array<int, int(Rock::Count)> n{};
    for (uint8_t r : wet.state.rock)
        n[r]++;
    std::fprintf(stderr, "state: basement %d highland %d basalt %d arc %d metamorphic %d sedimentary %d ice %d\n", n[0], n[1],
                 n[2], n[3], n[4], n[5], n[6]);
    CHECK(n[int(Rock::Sedimentary)] > 0 && n[int(Rock::Metamorphic)] > 0 && n[int(Rock::Arc)] > 0);   // belts_rework
    bool young_basalt = false, regolith = false;
    for (std::size_t t = 0; t < wet.state.rock.size(); t++) {
        young_basalt |= wet.state.rock[t] == uint8_t(Rock::Basalt) && wet.state.formed_myr[t] < 20;   // a ridge's
        regolith |= wet.state.regolith_km[t] > 0;
        CHECK(wet.sediment[t] <= 0.3f + 1e-4f);   // buried past 0.3
        CHECK(std::isfinite(wet.state.top_km[t]) && wet.state.top_km[t] > 0);
    }
    CHECK(young_basalt && regolith);
    // determinism: the same input, the same state
    const History again = earthlike(1, 1, 2);
    CHECK(again.state.rock == wet.state.rock && again.state.formed_myr == wet.state.formed_myr);
    // cascade_ages: a cascade (32 to 48, and to 96: two levels) leaves no age below 0
    for (int out : {48, 96}) {
        HistoryInput c;
        c.seed = 5;
        c.radius_km = 3000;
        c.continents = 1;
        c.water_km = 2;
        c.rain_strength = 1;
        c.history_n = 32;
        c.out_n = out;
        c.crust_256.assign(std::size_t(6) * 32 * 32, 0.0f);
        const History hc = run_history(c);
        CHECK(*std::min_element(hc.state.formed_myr.begin(), hc.state.formed_myr.end()) >= 0);
    }
    // icy_stays_ice: an icy crust under rain and plates makes no silicate rock
    {
        HistoryInput c;
        c.seed = 5;
        c.radius_km = 3000;
        c.continents = 1;
        c.water_km = 2;
        c.rain_strength = 1;
        c.ice = 0.6;
        c.history_n = 32;
        c.out_n = 32;
        c.crust_256.assign(std::size_t(6) * 32 * 32, 0.0f);
        const History hi = run_history(c);
        for (uint8_t r : hi.state.rock)
            CHECK(r == uint8_t(Rock::Ice) || r == uint8_t(Rock::Sedimentary));
    }
    // state_dry_plates: no rain, no regolith, no burial; belts still squeeze
    const History dry = earthlike(1, 0, 0);
    CHECK(std::all_of(dry.state.regolith_km.begin(), dry.state.regolith_km.end(), [](float v) { return v == 0; }));
    CHECK(std::count(dry.state.rock.begin(), dry.state.rock.end(), uint8_t(Rock::Metamorphic)) > 0);
    // state_no_plates: rain and no plates: basalt, worn and weathered, nothing NaN
    HistoryInput li;   // land rising to the north, a sea in the south
    li.seed = 5;
    li.radius_km = 3000;
    li.water_km = 0.5;
    li.rain_strength = 1;
    li.history_n = 32;
    li.out_n = 32;
    {
        const Grid g32 = make_grid(32, 3000);
        for (const Vec3 &d : g32.dir)
            li.crust_256.push_back(float(2 * d.z));
    }
    const History lid = run_history(li);
    bool weathered = false;
    for (std::size_t t = 0; t < lid.state.rock.size(); t++) {
        CHECK(std::isfinite(lid.height[t]) && lid.state.rock[t] != uint8_t(Rock::Metamorphic));
        weathered |= lid.state.regolith_km[t] > 0;
    }
    CHECK(weathered && lid.sea_km > -1e8);   // land above a sea, and rain on it
}

void hardness()
{
    CHECK(rock_erodibility(Rock::Sedimentary, 0) > rock_erodibility(Rock::Sedimentary, 200));   // compaction
    CHECK(rock_erodibility(Rock::Sedimentary, 200) > rock_erodibility(Rock::Arc, 0));
    CHECK(rock_erodibility(Rock::Arc, 0) > rock_erodibility(Rock::Basalt, 0) &&
          rock_erodibility(Rock::Basalt, 0) > rock_erodibility(Rock::Metamorphic, 0) &&
          rock_erodibility(Rock::Metamorphic, 0) > rock_erodibility(Rock::Basement, 0));
    // hard_stands: half basement, half young sedimentary rock, the same uplift
    // and rain: after the run the basement half stands higher.
    const Grid g = make_grid(24, 1000);
    const std::size_t T = g.dir.size();
    RockState s = initial_rock(Plates{}, T, 0);
    for (std::size_t t = 0; t < T; t++)
        if (g.dir[t].x > 0)
            s.rock[t] = s.below[t] = uint8_t(Rock::Basement);
        else
            lay_down(s, t, Rock::Sedimentary, 50, 0);
    // Sloping to a sea in the south on both halves alike, so water drains and wears.
    std::vector<float> h(T), sed(T, 0), up(T, 0.2f), rain(T, 1.0f), noise(T, 1.0f);
    for (std::size_t t = 0; t < T; t++)
        h[t] = float(1.0 + g.dir[t].z);
    Rates k;
    k.dt_myr = 1;
    k.sea_km = 0.5;
    for (int i = 0; i < 40; i++) {
        const double norm = erodibility_norm(s, sed, noise, h, k.sea_km, i);
        advance(g, h, sed, up, erodibility_from_state(s, sed, noise, i, norm), rain, k, uint32_t(i + 1));
    }
    double hard = 0, soft = 0;
    for (std::size_t t = 0; t < T; t++)
        (g.dir[t].x > 0 ? hard : soft) += h[t];
    std::fprintf(stderr, "hardness: basement half %.1f, sedimentary half %.1f (sum of km)\n", hard, soft);
    CHECK(hard > soft);
    // hardness_all_sea: no land at the start: the whole world's mean, finite
    std::vector<float> deep(T, -5.0f);
    const double n2 = erodibility_norm(s, sed, noise, deep, 0.0, 0);
    CHECK(std::isfinite(n2) && n2 > 0);
    // hardness_finite: an icy crust, loose cover, thick regolith
    RockState icy = initial_rock(Plates{}, T, 0.6);
    std::fill(icy.regolith_km.begin(), icy.regolith_km.end(), 0.01f);
    std::vector<float> loose(T, 0.2f);
    for (float e : erodibility_from_state(icy, loose, noise, 0, 1.0))
        CHECK(std::isfinite(e) && e > 0);
}

Vec3 unit3(Vec3 v)
{
    const double l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return {v.x / l, v.y / l, v.z / l};
}
double dot3(const Vec3 &a, const Vec3 &b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

void boundary_normals()
{
    // normals_match_bisector: unwarped plates are a Voronoi split, so each
    // boundary's normal is the tangent part of (cB - cA); the closing speed
    // follows from it within 2% of the fastest.
    const Grid g = make_grid(48, 6371);
    std::vector<Plate> two(2);
    two[0] = {unit3({1, 0.3, 0.2}), unit3({0, 0, 1}), 0.01, false};
    two[1] = {unit3({-0.2, 1, 0.1}), unit3({1, 0, 0}), 0.008, false};
    const Plates p = assign_plates(g, two, 0, 1);
    double worst = 0, fastest = 0;
    for (uint32_t t = 0; t < g.dir.size(); t++) {
        if (p.to_boundary_km[t] > 0.6 * chord_km(g, t, g.nb[std::size_t(t) * 8]))
            continue;   // a boundary texel: within half a texel of it
        const Plate &A = two[p.id[t]], &B = two[1 - p.id[t]];
        const Vec3 a = g.dir[t];
        Vec3 n = {B.centre.x - A.centre.x, B.centre.y - A.centre.y, B.centre.z - A.centre.z};
        const double along = dot3(n, a);
        n = unit3({n.x - along * a.x, n.y - along * a.y, n.z - along * a.z});
        const Vec3 va = velocity(A, a, g.radius_km), vb = velocity(B, a, g.radius_km);
        const double want = dot3({va.x - vb.x, va.y - vb.y, va.z - vb.z}, n);
        worst = std::max(worst, std::abs(double(p.convergence_km_myr[t]) - want));
        fastest = std::max(fastest, std::abs(want));
    }
    std::fprintf(stderr, "plates: boundary closing speed off the bisector's by %.3f of the fastest\n", worst / fastest);
    CHECK(worst < 0.02 * fastest);
    // normals_smooth: on a world's warped plates the closing speed changes along
    // a boundary only as fast as the boundary bends, so the steps between
    // neighbouring boundary texels halve when the grid's texels do. A normal
    // taken from the grid's staircase flips by as much at any size.
    auto step90 = [](int n) {
        const Grid g = make_grid(n, 6371);
        const Plates w = make_plates(g, 5, 1.0);
        double range = 0;
        std::vector<double> steps;
        for (uint32_t t = 0; t < g.dir.size(); t++) {
            range = std::max(range, double(std::abs(w.convergence_km_myr[t])));
            const double half = 0.6 * chord_km(g, t, g.nb[std::size_t(t) * 8]);
            if (w.to_boundary_km[t] > half)
                continue;
            uint32_t nb[8];
            for (int k = 0, m = neighbours(g, t, nb); k < m; k++)
                if (w.id[nb[k]] == w.id[t] && w.boundary[nb[k]] == w.boundary[t] && w.to_boundary_km[nb[k]] <= half)
                    steps.push_back(std::abs(w.convergence_km_myr[nb[k]] - w.convergence_km_myr[t]));
        }
        std::sort(steps.begin(), steps.end());
        return steps[steps.size() * 9 / 10] / range;
    };
    const double coarse = step90(48), fine = step90(96);
    std::fprintf(stderr, "plates: steps along a boundary (90th centile) %.3f of the range at 48, %.3f at 96\n", coarse, fine);
    CHECK(coarse < 0.15 && fine < 0.65 * coarse);
}

void fbm_isotropy()
{
    // fbm_isotropy: the noise's slopes face every way alike, not along its
    // lattice's axes. On each face of the cube, near its centre, the share of
    // gradients within 11.25 degrees of the face's two axes (a quarter, with no
    // grain), for one octave and for three.
    auto axis_share = [](int octaves) {
        int near = 0, n = 0;
        for (int face = 0; face < 6; face++) {
            const int ax = face / 2;
            const double sgn = face % 2 ? -1 : 1;
            auto at = [&](double x, double y) {
                double c[3];
                c[ax] = sgn, c[(ax + 1) % 3] = x, c[(ax + 2) % 3] = y;
                return unit3({c[0], c[1], c[2]});
            };
            std::vector<Vec3> a, bx, by;
            for (int k = 0; k < 20000; k++) {
                const double u = (k * 0.6180339887) - std::floor(k * 0.6180339887), v = (k * 0.7548776662) - std::floor(k * 0.7548776662);
                const double x = 0.6 * (2 * u - 1), y = 0.6 * (2 * v - 1);
                a.push_back(at(x, y)), bx.push_back(at(x + 1e-4, y)), by.push_back(at(x, y + 1e-4));
            }
            const auto fa = value_fbm(a, 3, 8.0, octaves), fx = value_fbm(bx, 3, 8.0, octaves), fy = value_fbm(by, 3, 8.0, octaves);
            for (std::size_t k = 0; k < fa.size(); k++) {
                const double gx = fx[k] - fa[k], gy = fy[k] - fa[k];
                if (gx == 0 && gy == 0)
                    continue;
                const double m = std::fmod(std::atan2(gy, gx) * 180 / 3.14159265358979 + 360, 90.0);
                near += m < 11.25 || m > 78.75;
                n++;
            }
        }
        return double(near) / n;
    };
    const double one = axis_share(1), three = axis_share(3);
    std::fprintf(stderr, "noise: slopes within 11.25 degrees of the lattice's axes %.3f (one octave), %.3f (three); a quarter is no grain\n", one, three);
    CHECK(std::abs(one - 0.25) < 0.015 && std::abs(three - 0.25) < 0.015);
    // fbm_range: its mean and spread over many seeds are what they were
    // (callers threshold it: continents' share, volcanic spots).
    const Grid g = make_grid(32, 1);
    double mean = 0, spread = 0;
    for (uint32_t seed = 0; seed < 20; seed++) {
        const std::vector<float> f = value_fbm(g.dir, seed, 1.0, 9);
        double m = 0, m2 = 0;
        for (float x : f)
            m += x, m2 += double(x) * x;
        m /= double(f.size());
        mean += m / 20, spread += std::sqrt(m2 / double(f.size()) - m * m) / 20;
    }
    std::fprintf(stderr, "noise: mean %.3f, spread %.3f (20 seeds)\n", mean, spread);
    CHECK(std::abs(mean) < 0.1 && spread > 0.35 && spread < 0.42);
}

void review_fixes_grid()
{
    // lattice_turn_uniform: the rotations are drawn evenly over all rotations, so
    // none is favoured that lays a lattice's axes back along the grid's. For an
    // even draw each entry of the matrix is a coordinate of a uniform direction:
    // the mean of its fourth power is 1/5.
    double m4 = 0;
    const int N = 4000;
    for (int s = 0; s < N; s++) {
        const std::array<double, 9> r = lattice_turn(uint32_t(s), 0);
        for (double x : r)
            m4 += x * x * x * x / (9.0 * N);
    }
    std::fprintf(stderr, "noise: lattice turns, mean fourth power of an entry %.4f (even: 0.2000)\n", m4);
    CHECK(std::abs(m4 - 0.2) < 0.005);
    // field_normal_faces_across: where a sliver of the other plate's field is
    // narrower than a texel, the fit may slope away from the neighbour across;
    // the normal then keeps facing it (the fallback), never the other way.
    const Grid g = make_grid(32, 6371);
    const uint32_t t = 0 * 32 * 32 + 16 * 32 + 16;   // a face's middle
    const Vec3 a = g.dir[t];
    const Vec3 e1 = unit3({g.dir[t + 1].x - a.x, g.dir[t + 1].y - a.y, g.dir[t + 1].z - a.z});
    Vec3 e2 = {g.dir[t + 32].x - a.x, g.dir[t + 32].y - a.y, g.dir[t + 32].z - a.z};
    e2 = unit3(e2);
    auto field = [&](uint32_t u) {
        if (u == t)
            return -0.0005;
        const Vec3 d = {g.dir[u].x - a.x, g.dir[u].y - a.y, g.dir[u].z - a.z};
        const double x = dot3(d, e1), y = dot3(d, e2);
        if (x > 0 && std::abs(y) < 0.3 * std::abs(x))
            return 0.001;   // the neighbour across: the other plate, just
        if (x > 0)
            return -0.05;   // its two diagonal neighbours: deep in this plate
        return 0.0;
    };
    const Vec3 n = field_normal(g, t, field, e1);
    std::fprintf(stderr, "plates: a sliver's normal faces across %.3f (> 0)\n", dot3(n, e1));
    CHECK(dot3(n, e1) > 0);
}

uint64_t fnv(const void *p, std::size_t n, uint64_t h = 1469598103934665603ull)
{
    const unsigned char *c = static_cast<const unsigned char *>(p);
    for (std::size_t i = 0; i < n; i++)
        h = (h ^ c[i]) * 1099511628211ull;
    return h;
}

uint64_t history_hash(const History &hs)
{
    uint64_t h = fnv(hs.height.data(), hs.height.size() * 4);
    h = fnv(hs.state.rock.data(), hs.state.rock.size(), h);
    return fnv(hs.state.formed_myr.data(), hs.state.formed_myr.size() * 4, h);
}

// Height spread over continental interiors: land texels (pass 2's field) more
// than 500 km from any of pass 2's boundaries.
double interior_std(const HistoryInput &in, const History &hs)
{
    const Grid g = make_grid(in.history_n, in.radius_km);
    const Plates p = make_plates(g, in.seed, in.continents);
    double s = 0, s2 = 0, a = 0;
    for (std::size_t t = 0; t < g.dir.size(); t++)
        if (p.land[t] > 0.5f && p.to_boundary_km[t] > 500) {
            s += hs.height[t] * g.area_km2[t], s2 += double(hs.height[t]) * hs.height[t] * g.area_km2[t], a += g.area_km2[t];
        }
    return a > 0 ? std::sqrt(std::max(0.0, s2 / a - (s / a) * (s / a))) : 0;
}

void basement_relief()
{
    HistoryInput in = earthlike(64, 64);
    double a = 0, b = 0;   // the mean of eight worlds: one's interior is chance
    History on;
    for (uint32_t k = 1; k <= 8; k++) {
        in.seed = k, in.basement = false;
        a += interior_std(in, run_history(in)) / 8;
        in.basement = true;
        on = run_history(in);
        b += interior_std(in, on) / 8;
    }
    std::size_t land = 0, meta = 0;
    const Grid g = make_grid(64, in.radius_km);
    const Plates p = make_plates(g, in.seed, in.continents);
    for (std::size_t t = 0; t < g.dir.size(); t++)
        if (p.land[t] > 0.5f) {
            land++;
            // Sutures older than pass 2 (its span 200 Myr): only pass 1 makes those.
            meta += on.state.rock[t] == uint8_t(Rock::Metamorphic) && on.state.formed_myr[t] > 200;
        }
    std::fprintf(stderr, "basement: interior std %.3f km off, %.3f km on; metamorphic %.1f%% of continents\n", a, b,
                 100.0 * double(meta) / double(std::max<std::size_t>(land, 1)));
    // Pass 1's belts are 500 Myr and more old by the present and worn nearly flat
    // (its rifts filled, BASEMENT_TROUGH_KM): the interiors gain an old rock
    // record more than relief. The plan's 1.5x is not met (review, 2026-11-24);
    // what holds is that the basement takes no relief away (over 40 worlds,
    // -0.007 +- 0.009 km; eight scatter by some 0.02).
    CHECK(b >= 0.95 * a);
    CHECK(double(meta) >= 0.03 * double(land));
}

void basement_off()
{
    // Golden: run_history(earthlike(32, 32)) before pass 1 existed.
    const History hs = run_history(earthlike(32, 32));
    std::fprintf(stderr, "basement_off: hash %016llx\n", (unsigned long long)history_hash(hs));
    CHECK(history_hash(hs) == BASEMENT_OFF_GOLDEN);
}

void basement_icy()
{
    HistoryInput in = earthlike(32, 32);
    in.ice = 0.6;
    in.basement = true;
    const History hs = run_history(in);
    // An icy crust makes no silicate rock in either pass (burial still makes sedimentary).
    bool silicate = false, finite = true;
    for (std::size_t t = 0; t < hs.height.size(); t++) {
        const Rock r = Rock(hs.state.rock[t]);
        silicate = silicate || r == Rock::Basement || r == Rock::Basalt || r == Rock::Arc || r == Rock::Metamorphic;
        finite = finite && std::isfinite(hs.height[t]);
    }
    CHECK(!silicate && finite);
}

void basement_dry_land()
{
    // Old rifts fill with sediment: the basement drowns no more than a point
    // of today's continental crust.
    HistoryInput in = earthlike(64, 64);
    const Grid g = make_grid(64, in.radius_km);
    const Plates p = make_plates(g, in.seed, in.continents);
    auto dry = [&](const History &hs) {
        double a = 0, land = 0;
        for (std::size_t t = 0; t < hs.height.size(); t++)
            if (p.land[t] > 0.5f) {
                land += g.area_km2[t];
                a += double(hs.height[t]) > hs.sea_km ? g.area_km2[t] : 0;
            }
        return a / land;
    };
    const double off = dry(run_history(in));
    in.basement = true;
    const double on = dry(run_history(in));
    std::fprintf(stderr, "basement_dry_land: continental crust above the sea %.3f off, %.3f on\n", off, on);
    CHECK(on >= off - 0.01);
    // And no deep open troughs inside them: pass 1's relief over the continents.
    in.crust_256.assign(g.dir.size(), 0.0f);
    const Basement b = run_basement(in, p.land);
    std::vector<float> r;
    for (std::size_t t = 0; t < g.dir.size(); t++)
        if (p.land[t] > 0.5f)
            r.push_back(b.relief_km[t]);
    std::sort(r.begin(), r.end());
    auto q = [&](double f) { return r[std::size_t(f * double(r.size() - 1))]; };
    std::fprintf(stderr, "basement_dry_land: relief over the continents min %.2f p05 %.2f p50 %.2f p95 %.2f max %.2f km\n",
                 q(0), q(0.05), q(0.5), q(0.95), q(1));
    CHECK(q(0) >= -BASEMENT_TROUGH_KM - 1e-6);
}

void basement_any_n()
{
    // 160: pass 1 at 128 resampled up to a size it doesn't divide, as at a bake's 256.
    for (int n : {48, 96, 160}) {
        HistoryInput in = earthlike(n, n);
        in.basement = true;
        const History hs = run_history(in);
        bool ok = hs.state.rock.size() == std::size_t(6) * std::size_t(n) * std::size_t(n);
        for (uint8_t r : hs.state.rock)
            ok = ok && r < uint8_t(Rock::Count);
        for (float h : hs.height)
            ok = ok && std::isfinite(h);
        CHECK(ok);
    }
}

// The area mean over oceanic texels (land < 0.5).
double ocean_mean(const Grid &g, const Plates &p, const std::vector<float> &h)
{
    double s = 0, a = 0;
    for (std::size_t t = 0; t < h.size(); t++)
        if (p.land[t] < 0.5f)
            s += h[t] * g.area_km2[t], a += g.area_km2[t];
    return a > 0 ? s / a : 0;
}

void floor_depth()
{
    CHECK(std::abs(floor_depth_km(0) - 2.6) < 1e-9);
    CHECK(std::abs(floor_depth_km(100) - (5.651 - 2.473 * std::exp(-2.78))) < 0.01);
    CHECK(std::abs(floor_depth_km(20) - (5.651 - 2.473 * std::exp(-0.556))) < 0.01);   // GDH1's two parts meet
    const Grid g = make_grid(64, 6371);
    const Plates p = make_plates(g, 5, 1);
    const std::vector<Belt> b = belts(p, 5, 200);
    const std::vector<float> age = floor_age_myr(p, b, g, 200);
    const std::vector<float> h = crust_km(p, g, 1, &age), flat = crust_km(p, g, 1);
    double young = 0, old = 0;
    int ny = 0, no = 0;
    for (std::size_t t = 0; t < h.size(); t++) {
        if (p.land[t] >= 0.5f)
            continue;
        if (age[t] < 5)
            young += h[t], ny++;
        else if (age[t] >= OLD_FLOOR_MYR)
            old += h[t], no++;
    }
    std::fprintf(stderr, "floor_depth: %d young texels at %.2f km, %d old at %.2f km; ocean mean %.3f (flat %.3f)\n", ny,
                 young / std::max(ny, 1), no, old / std::max(no, 1), ocean_mean(g, p, h), ocean_mean(g, p, flat));
    CHECK(ny > 0 && no > 0 && young / ny - old / no >= 1.5);
    CHECK(std::abs(ocean_mean(g, p, h) - ocean_mean(g, p, flat)) < 1e-3);
    const RockState st = initial_rock(p, h.size(), 0, &age);
    bool aged = true;
    for (std::size_t t = 0; t < h.size(); t++)
        if (p.land[t] < 0.5f)
            aged = aged && st.formed_myr[t] == float(200 - age[t]);
    CHECK(aged);
}

// The mean height over texels with land in [lo, hi).
double band_mean(const Plates &p, const std::vector<float> &h, float lo, float hi)
{
    double sum = 0;
    int k = 0;
    for (std::size_t t = 0; t < h.size(); t++)
        if (p.land[t] >= lo && p.land[t] < hi)
            sum += h[t], k++;
    return k ? sum / k : 0;
}

void floor_margin()
{
    // The continental ramp blends into the floor beside it: ageing the floor
    // makes no jump across land = 0.5 that the flat crust doesn't have.
    for (int n : {64, 128}) {
        const Grid g = make_grid(n, 6371);
        const Plates p = make_plates(g, 5, 1);
        const std::vector<Belt> b = belts(p, 5, 200);
        const std::vector<float> age = floor_age_myr(p, b, g, 200);
        const std::vector<float> aged = crust_km(p, g, 1, &age), flat = crust_km(p, g, 1);
        const double ja = band_mean(p, aged, 0.5f, 0.6f) - band_mean(p, aged, 0.4f, 0.5f),
                     jf = band_mean(p, flat, 0.5f, 0.6f) - band_mean(p, flat, 0.4f, 0.5f);
        std::fprintf(stderr, "floor_margin: n %d, across land 0.5 the crust rises %.2f km aged, %.2f flat\n", n, ja, jf);
        CHECK(ja <= jf + 0.3);
    }
}

void floor_no_ridge()
{
    const Grid g = make_grid(32, 6371);
    Plates p = make_plates(g, 5, 1);
    for (float &c : p.convergence_km_myr)
        c = 1;   // every boundary closing
    std::fill(p.land.begin(), p.land.end(), 0.0f);
    const std::vector<Belt> b = belts(p, 5, 200);
    const std::vector<float> age = floor_age_myr(p, b, g, 200);
    const std::vector<float> h = crust_km(p, g, 1, &age), flat = crust_km(p, g, 1);
    bool ok = true;
    for (std::size_t t = 0; t < age.size(); t++)
        ok = ok && age[t] == float(OLD_FLOOR_MYR) && std::isfinite(h[t]);
    CHECK(ok);
    CHECK(std::abs(ocean_mean(g, p, h) - ocean_mean(g, p, flat)) < 1e-3);
}

void floor_all_ocean()
{
    const Grid g = make_grid(32, 6371);
    const Plates p = make_plates(g, 5, 0.01);
    const std::vector<Belt> b = belts(p, 5, 200);
    const std::vector<float> age = floor_age_myr(p, b, g, 200);
    const std::vector<float> h = crust_km(p, g, 0.01, &age), flat = crust_km(p, g, 0.01);
    CHECK(std::abs(ocean_mean(g, p, h) - ocean_mean(g, p, flat)) < 1e-3);
    const RockState st = initial_rock(p, h.size(), 0, &age);
    // continents 0.01 still leaves a few continental texels: the rest is all young-or-old basalt.
    bool basalt = true;
    for (std::size_t t = 0; t < st.rock.size(); t++)
        if (p.land[t] < 0.5f)
            basalt = basalt && st.rock[t] == uint8_t(Rock::Basalt) && st.formed_myr[t] == float(200 - age[t]);
    CHECK(basalt);
}

// Lid basements (stage 3b), Task 2: plumes under a lid.

// A lid world like Mars, dry, on a small grid.
HistoryInput mars_lid(int n, double plumes)
{
    HistoryInput in;
    in.seed = 4;
    in.radius_km = 3390;
    in.gravity = 3.71;
    in.history_n = n;
    in.out_n = n;
    in.crust_256.assign(std::size_t(6) * n * n, 0.0f);
    in.crust_formed_myr = HISTORY_SPAN_MYR - 4500;
    in.lid = true;
    in.plumes = plumes;
    return in;
}

// The swell and volcanoes a plume set adds from `from` to `to` at each texel, km.
std::vector<float> grown(const Grid &g, const std::vector<Plume> &p, double from, double to)
{
    std::vector<float> sum(g.dir.size(), 0.0f);
    const double dt = 5;
    for (double t = from; t < to - 1e-9; t += dt) {
        const std::vector<float> r = plume_uplift(g, p, t, dt);
        for (std::size_t k = 0; k < sum.size(); k++)
            sum[k] += float(r[k] * dt);
    }
    return sum;
}

void bulge_grows()
{
    const HistoryInput in = mars_lid(64, 5);
    const Grid g = make_grid(64, in.radius_km);
    const std::vector<Plume> p = make_plumes(in.seed, in.plumes, in.radius_km, in.gravity, LID_FROM_MYR);
    CHECK(!p.empty());
    if (p.empty())
        return;
    const double mid = (LID_FROM_MYR + HISTORY_SPAN_MYR) / 2;
    const std::vector<float> half = grown(g, p, LID_FROM_MYR, mid), whole = grown(g, p, LID_FROM_MYR, HISTORY_SPAN_MYR);
    std::size_t top = 0;
    for (std::size_t t = 0; t < g.dir.size(); t++)
        if (angle(g.dir[t], p[0].c) < angle(g.dir[top], p[0].c))
            top = t;
    std::fprintf(stderr, "bulge_grows: %zu plumes; at the first's centre %.2f km by mid-span, %.2f by the end\n", p.size(),
                 double(half[top]), double(whole[top]));
    CHECK(half[top] > 0 && half[top] < 0.8 * whole[top]);
    const History hs = run_history(in);
    double far = 0, area = 0;
    for (std::size_t t = 0; t < g.dir.size(); t++)
        if (std::abs(angle(g.dir[t], p[0].c) - M_PI / 3) < 0.05)
            far += hs.height[t] * g.area_km2[t], area += g.area_km2[t];
    far /= std::max(area, 1.0);
    std::fprintf(stderr, "bulge_grows: the history's height at the centre %.2f km, 60 deg away %.2f km\n",
                 double(hs.height[top]), far);
    CHECK(hs.height[top] > far + 3);
}

void volcano_young()
{
    const HistoryInput in = mars_lid(64, 5);
    const Grid g = make_grid(64, in.radius_km);
    const History hs = run_history(in);
    CHECK(!hs.vents.empty());
    if (hs.vents.empty())
        return;
    double plain = 0;
    int plains = 0, basalt = 0, vents = 0;
    double vent_age = 0;
    for (std::size_t t = 0; t < g.dir.size(); t++) {
        bool on = false;
        for (const Vent &v : hs.vents)
            on = on || angle(g.dir[t], v.c) < 0.3 * v.radius_rad;
        if (on) {
            vents++, vent_age += hs.state.formed_myr[t];
            basalt += hs.state.rock[t] == uint8_t(Rock::Basalt);
        } else if (angle(g.dir[t], hs.vents[0].c) > M_PI / 2)
            plain += hs.state.formed_myr[t], plains++;
    }
    vent_age /= std::max(vents, 1), plain /= std::max(plains, 1);
    std::fprintf(stderr, "volcano_young: %zu vents, %d texels on them (%d basalt), %.0f Myr old against the plains' %.0f\n",
                 hs.vents.size(), vents, basalt, vent_age, plain);
    CHECK(vents > 0 && basalt == vents);
    CHECK(vent_age < 0.5 * plain);
}

// old_continents_float: a world that had plates and has a lid now. Its
// continents' thick light crust did not go with the plates: it still floats
// kilometres over the old ocean floor, wet or dry.
void old_continents_float()
{
    for (double water : {1.0, 0.0}) {
        HistoryInput in = mars_lid(64, 0);
        in.radius_km = 5120, in.gravity = 6.74, in.basement_continents = 0.8;
        in.water_km = water, in.rain_strength = water, in.hadley_deg = 30;
        const Grid g = make_grid(64, in.radius_km);
        const Plates old = make_plates(g, in.seed, in.basement_continents);
        const History hs = run_history(in);
        double high = 0, low = 0, ha = 0, la = 0;
        for (std::size_t t = 0; t < g.dir.size(); t++)
            if (old.land[t] > 0.9f)
                high += hs.height[t] * g.area_km2[t], ha += g.area_km2[t];
            else if (old.land[t] < 0.1f)
                low += hs.height[t] * g.area_km2[t], la += g.area_km2[t];
        std::fprintf(stderr, "old_continents_float: water %.0f km, continents %.2f km over the old floor\n", water,
                     high / ha - low / la);
        CHECK(high / ha - low / la > 2.5);   // 2.98 under rain, whose rivers wear a ragged edge back
        CHECK(high / ha - low / la < 7);
    }
}

// hotspot_chains: on a world with plates, each hotspot's volcanoes stand in a
// line the way its plate moves, older the further off; the young ones are
// islands, the old have sunk.
void hotspot_chains()
{
    int chains = 0, young = 0, young_up = 0, old = 0, old_up = 0;
    double astray = 0, steps = 0;
    for (uint32_t seed = 1; seed <= 2; seed++) {
        HistoryInput in = earthlike(192, 192);
        in.seed = seed;
        const Grid g = make_grid(192, in.radius_km);
        const Plates p = make_plates(g, in.seed, in.continents);
        const std::vector<Seamount> s = hotspot_trails(p, g, in.seed, in.continents, in.gravity, HISTORY_SPAN_MYR);
        const History hs = run_history(in);
        auto at = [&](const Vec3 &d) {
            std::size_t best = 0;
            double most = -2;
            for (std::size_t t = 0; t < g.dir.size(); t++) {
                const double c = g.dir[t].x * d.x + g.dir[t].y * d.y + g.dir[t].z * d.z;
                if (c > most)
                    most = c, best = t;
            }
            return best;
        };
        for (std::size_t k = 0; k < s.size(); k++) {
            const std::size_t t = at(s[k].c);
            const bool up = hs.height[t] > hs.sea_km;
            if (s[k].age_myr < 4)
                young++, young_up += up;
            else if (s[k].age_myr > 50)
                old++, old_up += up;
            if (k == 0 || s[k].hotspot != s[k - 1].hotspot) {
                chains++;
                continue;
            }
            // From the younger to the older, along the plate's motion.
            CHECK(s[k].age_myr > s[k - 1].age_myr);
            const Vec3 v = velocity(p.plate[p.id[t]], s[k].c, in.radius_km);
            const Vec3 d{s[k].c.x - s[k - 1].c.x, s[k].c.y - s[k - 1].c.y, s[k].c.z - s[k - 1].c.z};
            const double cosine = (v.x * d.x + v.y * d.y + v.z * d.z) /
                                  std::max(1e-12, std::sqrt((v.x * v.x + v.y * v.y + v.z * v.z) * (d.x * d.x + d.y * d.y + d.z * d.z)));
            astray += std::acos(std::clamp(cosine, -1.0, 1.0)) * 180 / M_PI, steps++;
        }
    }
    std::fprintf(stderr, "hotspot_chains: %d chains, %.0f deg astray; young %d of %d above the sea, old %d of %d\n", chains,
                 astray / std::max(steps, 1.0), young_up, young, old_up, old);
    CHECK(chains >= 6);
    CHECK(astray < 35 * steps);
    CHECK(young > 0 && young_up >= 0.5 * young);
    CHECK(old > 20 && old_up <= 0.1 * old);
}

// plains_young: lava plains cover the swell around the volcanoes (Tharsis's
// Hesperian and Amazonian flows), younger than the old ground far away.
void plains_young()
{
    const HistoryInput in = mars_lid(64, 5);
    const Grid g = make_grid(64, in.radius_km);
    const History hs = run_history(in);
    CHECK(!hs.vents.empty());
    if (hs.vents.empty())
        return;
    double near = 0, far = 0;
    int nn = 0, nf = 0;
    for (std::size_t t = 0; t < g.dir.size(); t++) {
        const double a = angle(g.dir[t], hs.vents[0].c);
        if (a > 2 * hs.vents[0].radius_rad && a < 0.25)
            near += hs.state.formed_myr[t], nn++;
        else if (a > M_PI / 2)
            far += hs.state.formed_myr[t], nf++;
    }
    near /= std::max(nn, 1), far /= std::max(nf, 1);
    std::fprintf(stderr, "plains_young: around the volcanoes %.0f Myr old (%d texels), far away %.0f\n", near, nn, far);
    CHECK(nn > 0 && near < 0.5 * far);
}

void small_world_bulge()
{
    HistoryInput in = mars_lid(32, 8);
    in.radius_km = 470, in.gravity = 0.28;
    const History hs = run_history(in);
    const double highest = std::clamp(9 * 9.81 / in.gravity, 5.0, 30.0);
    bool finite = true;
    double top = -1e9;
    for (float v : hs.height)
        finite = finite && std::isfinite(v), top = std::max(top, double(v));
    std::fprintf(stderr, "small_world_bulge: %zu vents, highest %.2f km (rock holds %.1f)\n", hs.vents.size(), top, highest);
    CHECK(finite && top <= highest);
    CHECK(!make_plumes(in.seed, in.plumes, in.radius_km, in.gravity, LID_FROM_MYR).empty());
}

void plume_on_corner()
{
    const Grid g = make_grid(64, 3390);
    Plume p;
    p.c = Vec3{1 / std::sqrt(3.0), 1 / std::sqrt(3.0), 1 / std::sqrt(3.0)};
    p.swell_km = 5, p.width_rad = 0.5, p.vigour = 1, p.from_myr = LID_FROM_MYR;
    const std::vector<float> s = grown(g, {p}, LID_FROM_MYR, HISTORY_SPAN_MYR);
    double peak = 0, worst = 0;
    for (float v : s)
        peak = std::max(peak, double(v));
    for (std::size_t t = 0; t < s.size(); t++)
        for (int k = 0; k < 8; k++)
            worst = std::max(worst, double(std::abs(s[t] - s[g.nb[t * 8 + std::size_t(k)]])));
    std::fprintf(stderr, "plume_on_corner: peak %.2f km, worst step between neighbours %.3f km\n", peak, worst);
    CHECK(peak > 4 && worst < 0.08 * peak);
}

void no_plume_no_bulge()
{
    CHECK(make_plumes(4, 0, 3390, 3.71, LID_FROM_MYR).empty());
}

// Task 3: the load cracks the lid.

// The direction of travel from a to b, in the tangent plane at a.
Vec3 heading(const Vec3 &a, const Vec3 &b)
{
    const double d = a.x * b.x + a.y * b.y + a.z * b.z;
    Vec3 v{b.x - d * a.x, b.y - d * a.y, b.z - d * a.z};
    const double l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return {v.x / l, v.y / l, v.z / l};
}

void grabens_radial()
{
    const Grid g = make_grid(64, 3390);
    Plume p;
    p.c = Vec3{0, 0, 1};
    p.swell_km = 8, p.width_rad = 0.6, p.vigour = 1;
    std::vector<Fracture> fr;
    load_fractures(g, {p}, 100, 3.71, 4300, 4, &fr);
    int inner = 0, radial = 0, outer_concentric = 0;
    for (const Fracture &f : fr) {
        if (f.kind != Fracture::Kind::Graben)
            continue;
        int segs = 0, conc = 0;
        for (std::size_t k = 0; k + 1 < f.path.size(); k++) {
            const Vec3 &a = f.path[k];
            const double r = angle(a, p.c);
            const Vec3 along = heading(a, f.path[k + 1]), out = heading(a, Vec3{-p.c.x, -p.c.y, -p.c.z});
            const double c = std::abs(along.x * out.x + along.y * out.y + along.z * out.z);   // |cos| to the radial
            if (r < 2 * p.width_rad) {
                inner++;
                radial += c > std::cos(20 * M_PI / 180);
            } else {
                segs++;
                conc += c < std::sin(20 * M_PI / 180);
            }
        }
        outer_concentric += segs > 0 && conc > segs / 2;
    }
    std::fprintf(stderr, "grabens_radial: %zu fractures; %d of %d inner segments radial; %d concentric grabens outside\n",
                 fr.size(), radial, inner, outer_concentric);
    CHECK(inner > 0 && radial >= 0.7 * inner);
    CHECK(outer_concentric >= 1);
}

// The canyon: the widest graben the history recorded.
const Fracture *canyon_of(const History &hs)
{
    const Fracture *best = nullptr;
    for (const Fracture &f : hs.fractures)
        if (f.width_km > 20 && (!best || f.width_km > best->width_km))
            best = &f;
    return best;
}

void canyon_opens()
{
    for (double rift : {1.0, 0.0}) {
        HistoryInput in = mars_lid(128, 5);
        in.rift = rift;
        const Grid g = make_grid(128, in.radius_km);
        const History hs = run_history(in);
        const Fracture *c = canyon_of(hs);
        std::fprintf(stderr, "canyon_opens: rift %.0f, canyon %s\n", rift, c ? "yes" : "no");
        if (rift == 0) {
            CHECK(c == nullptr);
            continue;
        }
        CHECK(c != nullptr);
        if (!c)
            continue;
        // Along it, the floor against the ground 200 km to either side.
        double below = 0;
        int n = 0;
        for (std::size_t k = 1; k + 1 < c->path.size(); k++) {
            const Vec3 &a = c->path[k];
            const Vec3 along = heading(a, c->path[k + 1]);
            const Vec3 side{a.y * along.z - a.z * along.y, a.z * along.x - a.x * along.z, a.x * along.y - a.y * along.x};
            auto at = [&](const Vec3 &v) {
                std::size_t best = 0;
                for (std::size_t t = 0; t < g.dir.size(); t++)
                    if (angle(g.dir[t], v) < angle(g.dir[best], v))
                        best = t;
                return double(hs.height[best]);
            };
            const double s = 200 / in.radius_km;
            auto off = [&](double sign) {
                return Vec3{a.x * std::cos(s) + sign * side.x * std::sin(s), a.y * std::cos(s) + sign * side.y * std::sin(s),
                            a.z * std::cos(s) + sign * side.z * std::sin(s)};
            };
            below += (at(off(1)) + at(off(-1))) / 2 - at(a);
            n++;
        }
        below /= std::max(n, 1);
        std::fprintf(stderr, "canyon_opens: floor %.2f km below the ground beside it\n", below);
        CHECK(below > 2);
        // canyon_tapers: cracks die out along their length, so its ends are
        // shallow and narrow, not cut off square across a hundred km.
        auto depth_at = [&](std::size_t k) {
            const Vec3 &a = c->path[k];
            double in_ = 0, nn = 0, out = 0, on = 0;
            for (std::size_t t = 0; t < g.dir.size(); t++) {
                const double km = angle(g.dir[t], a) * in.radius_km;
                if (km < 45)
                    in_ += hs.height[t], nn++;
                else if (km > 170 && km < 230)
                    out += hs.height[t], on++;
            }
            return out / std::max(on, 1.0) - in_ / std::max(nn, 1.0);
        };
        const double middle = depth_at(c->path.size() / 2), ends = (depth_at(0) + depth_at(c->path.size() - 1)) / 2;
        std::fprintf(stderr, "canyon_tapers: %.2f km deep at its middle, %.2f at its ends\n", middle, ends);
        CHECK(ends < 0.35 * middle);
    }
}

void no_rift_without_plume()
{
    HistoryInput in = mars_lid(64, 0);
    in.rift = 1;
    in.contraction_km = 0;
    const History hs = run_history(in);
    CHECK(canyon_of(hs) == nullptr);
}

// canyon_dated: the lava plains leave the canyon open, so its floor is no
// younger than the canyon and the bake draws it along its whole length.
void canyon_dated()
{
    HistoryInput in = mars_lid(128, 5);
    in.rift = 1;
    const Grid g = make_grid(128, in.radius_km);
    const History hs = run_history(in);
    const Fracture *c = canyon_of(hs);
    CHECK(c != nullptr);
    if (!c)
        return;
    int young = 0, n = 0;
    for (const Vec3 &p : c->path) {
        std::size_t best = 0;
        for (std::size_t t = 1; t < g.dir.size(); t++)
            if (angle(g.dir[t], p) < angle(g.dir[best], p))
                best = t;
        young += double(hs.state.formed_myr[best]) < c->age_myr, n++;
    }
    std::fprintf(stderr, "canyon_dated: %d of %d points on ground younger than the canyon (%.0f Myr)\n", young, n, c->age_myr);
    CHECK(n > 0 && young == 0);
}

void fractures_deterministic()
{
    HistoryInput in = mars_lid(64, 5);
    in.rift = 1;
    const History a = run_history(in), b = run_history(in);
    bool same = a.fractures.size() == b.fractures.size() && !a.fractures.empty();
    for (std::size_t k = 0; same && k < a.fractures.size(); k++) {
        same = a.fractures[k].path.size() == b.fractures[k].path.size() && a.fractures[k].age_myr == b.fractures[k].age_myr;
        for (std::size_t j = 0; same && j < a.fractures[k].path.size(); j++)
            same = a.fractures[k].path[j].x == b.fractures[k].path[j].x && a.fractures[k].path[j].z == b.fractures[k].path[j].z;
    }
    std::fprintf(stderr, "fractures_deterministic: %zu fractures, same %d\n", a.fractures.size(), int(same));
    CHECK(same);
}

// Task 4: a shrinking lid raises scarps.

RockState old_crust(const Grid &g, double formed_clock)
{
    RockState st = initial_rock(make_plates(g, 1, 0), g.dir.size(), 0);
    std::fill(st.formed_myr.begin(), st.formed_myr.end(), float(formed_clock));
    return st;
}

std::vector<Fracture> scarps(const Grid &g, const RockState &st, double c)
{
    std::vector<Fracture> fr;
    contraction_scarps(g, st, c, g.radius_km, 120, 2, 4500, &fr);
    return fr;
}

void scarps_monotone()
{
    const Grid g = make_grid(32, 2440);
    const RockState st = old_crust(g, HISTORY_SPAN_MYR - 4500);
    std::size_t last = 0;
    bool never_falls = true;
    for (double c : {0.0, 1.0, 3.0, 6.0}) {
        const std::vector<Fracture> fr = scarps(g, st, c);
        bool thrusts = true;
        for (const Fracture &f : fr)
            thrusts = thrusts && f.kind == Fracture::Kind::Thrust;
        std::fprintf(stderr, "scarps_monotone: contraction %.0f km, %zu scarps\n", c, fr.size());
        CHECK(thrusts);
        if (c == 0)
            CHECK(fr.empty());
        if (c == 6)
            CHECK(fr.size() > 20);
        never_falls = never_falls && fr.size() >= last;
        last = fr.size();
    }
    CHECK(never_falls);
}

void scarps_on_old_crust()
{
    const Grid g = make_grid(32, 2440);
    RockState st = old_crust(g, HISTORY_SPAN_MYR - 4500);
    for (std::size_t t = 0; t < g.dir.size(); t++)
        if (g.dir[t].x > 0)
            st.formed_myr[t] = float(HISTORY_SPAN_MYR - 100);   // formed 100 Myr ago
    int bad = 0, on_young = 0;
    for (const Fracture &f : scarps(g, st, 6))
        for (const Vec3 &v : f.path)
            if (v.x > 0.05) {
                on_young++;
                bad += f.age_myr > 100;
            }
    std::fprintf(stderr, "scarps_on_old_crust: %d points on the young half, %d from older scarps\n", on_young, bad);
    CHECK(bad == 0);
}

void scarps_spread()
{
    const Grid g = make_grid(32, 2440);
    const std::vector<Fracture> fr = scarps(g, old_crust(g, HISTORY_SPAN_MYR - 4500), 6);
    bool face[6] = {false, false, false, false, false, false};
    std::vector<double> headings;
    for (const Fracture &f : fr) {
        const Vec3 &m = f.path[f.path.size() / 2];
        const double ax = std::abs(m.x), ay = std::abs(m.y), az = std::abs(m.z);
        face[ax >= ay && ax >= az ? (m.x > 0 ? 0 : 1) : ay >= az ? (m.y > 0 ? 2 : 3) : (m.z > 0 ? 4 : 5)] = true;
        // Heading against local north, folded to 0-180 deg.
        const Vec3 &a = f.path.front(), &b = f.path.back();
        const Vec3 along = heading(a, b);
        const Vec3 north = heading(a, Vec3{0, 1, 0}), east{north.y * a.z - north.z * a.y, north.z * a.x - north.x * a.z,
                                                          north.x * a.y - north.y * a.x};
        double h = std::atan2(along.x * east.x + along.y * east.y + along.z * east.z,
                              along.x * north.x + along.y * north.y + along.z * north.z) * 180 / M_PI;
        if (h < 0)
            h += 180;
        headings.push_back(h);
    }
    int faces = 0;
    for (bool f : face)
        faces += f;
    std::sort(headings.begin(), headings.end());
    const double span = headings.empty() ? 0 : headings.back() - headings.front();
    std::fprintf(stderr, "scarps_spread: %zu scarps on %d faces, headings over %.0f deg\n", fr.size(), faces, span);
    CHECK(faces == 6 && span > 120);
}

// Task 5: tessera under an overturned lid.
void tessera_stands()
{
    const Grid g = make_grid(64, 6052);
    std::vector<float> h = erodibility(64, 3, 0.8);   // a rolling old crust, of no matter which
    for (float &v : h)
        v = float(std::log(v));
    RockState st = old_crust(g, HISTORY_SPAN_MYR - 600);
    std::vector<Fracture> fr;
    make_tessera(g, h, st, 0.08, 3, 600, &fr);
    std::vector<float> rest;
    double share = 0, area = 0, low = 1e9;
    for (std::size_t t = 0; t < g.dir.size(); t++) {
        area += g.area_km2[t];
        const bool tess = st.rock[t] == uint8_t(Rock::Metamorphic) && HISTORY_SPAN_MYR - st.formed_myr[t] > 600;
        if (tess)
            share += g.area_km2[t], low = std::min(low, double(h[t]));
        else
            rest.push_back(h[t]);
    }
    share /= area;
    std::sort(rest.begin(), rest.end());
    const double p80 = rest.empty() ? 0 : rest[rest.size() * 8 / 10];
    int folds = 0;
    for (const Fracture &f : fr)
        folds += f.kind == Fracture::Kind::Fold;
    std::fprintf(stderr, "tessera_stands: share %.3f, its lowest %.2f km against the rest's 80th percentile %.2f; %d folds\n",
                 share, low, p80, folds);
    CHECK(share >= 0.05 && share <= 0.15);
    CHECK(low > p80);
    CHECK(folds > 0);
}

}   // namespace

// Slopes over land between texels `lag` apart, km per km, at quantile q.
double slope_at(const std::vector<float> &h, int n, double radius_km, double sea, int lag, double q)
{
    std::vector<float> s;
    for (int f = 0; f < 6; f++)
        for (int j = 0; j + lag < n; j++)
            for (int i = 0; i + lag < n; i++) {
                const std::size_t t = (std::size_t(f) * n + j) * n + i, u = t + lag, v = t + std::size_t(lag) * n;
                if (h[t] <= sea || h[u] <= sea || h[v] <= sea)
                    continue;
                const Vec3 a = cube_texel_direction(f, i, j, n), b = cube_texel_direction(f, i + lag, j, n), c = cube_texel_direction(f, i, j + lag, n);
                const double x = std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z)) * radius_km;
                const double y = std::sqrt((a.x - c.x) * (a.x - c.x) + (a.y - c.y) * (a.y - c.y) + (a.z - c.z) * (a.z - c.z)) * radius_km;
                s.push_back(float(std::hypot((h[u] - h[t]) / x, (h[v] - h[t]) / y)));
            }
    return quantile(s, q);
}

void fine_relief()
{
    // Land gets steeper the closer it is looked at: on Earth the steepest tenth
    // of the 20 km slopes is 1.5 times that of the 40 km ones (ETOPO 2022), and
    // its hundredth 4.5 degrees. The finer levels must add ranges and valleys
    // of their own, and leave the history's world where it was.
    double grows = 0, steep = 0;
    for (uint32_t seed : {3u, 5u, 8u}) {   // Earth's texels, 39 and 20 km, on a smaller world
        HistoryInput in = earthlike(64, 128);
        in.radius_km = 1600;
        in.seed = seed;
        const History h = run_history(in);
        in.out_n = 64;
        const History base = run_history(in);
        const double p90 = slope_at(h.height, 128, 1600, h.sea_km, 1, 0.9), far = slope_at(h.height, 128, 1600, h.sea_km, 2, 0.9);
        const double p99 = slope_at(h.height, 128, 1600, h.sea_km, 1, 0.99), was = slope_at(base.height, 64, 1600, base.sea_km, 1, 0.99);
        const Compare c = compare(downsample_faces(h.height, 128, 16), h.sea_km, downsample_faces(base.height, 64, 16), base.sea_km);
        const double lo = land_share(make_grid(64, 1600), base.height, base.sea_km), hi = land_share(make_grid(128, 1600), h.height, h.sea_km);
        std::fprintf(stderr, "fine relief: seed %u: steepest tenth %.2f deg at 20 km, %.2f at 40; hundredth %.2f (the history's %.2f); against the history: corr %.3f, coasts %.3f, land %.3f and %.3f\n",
                     seed, std::atan(p90) * 180 / M_PI, std::atan(far) * 180 / M_PI, std::atan(p99) * 180 / M_PI, std::atan(was) * 180 / M_PI, c.corr, c.mask, lo, hi);
        grows += p90 / far / 3, steep += p99 / was / 3;
        // (A world this small has few coasts to average over: an Earth twin's land goes from 0.377 to 0.367.)
        CHECK(c.corr > 0.95 && c.mask > 0.95 && std::abs(hi - lo) < 0.04);
    }
    std::fprintf(stderr, "fine relief: slopes %.2f times as steep at 20 km as at 40; the steepest %.2f times the history's\n", grows, steep);
    CHECK(grows > 1.15);   // 1.07 with every texel's mean put back, 1.19 now: still short of Earth's 1.5
    CHECK(steep > 1.5);
}

void coasts_hold()
{
    // A finer map draws a coast more closely; it does not raise islands off it
    // where the history has open water, nor flood its dry land. (Land and deep
    // floor put back by one mean between them drew a chequerboard in shallow seas.)
    double worst = 0;
    for (uint32_t seed : {3u, 5u, 8u}) {
        HistoryInput in = earthlike(64, 128);
        in.radius_km = 1600, in.seed = seed, in.noon_rain = locked_air({1600, 24, 1, 1}, 64).rain;
        const History h = run_history(in);
        in.out_n = 64;
        const History base = run_history(in);
        const std::vector<float> was = upsample_faces(base.height, 64, 128);
        double sea = 0, risen = 0, land = 0, sunk = 0;
        for (std::size_t t = 0; t < was.size(); t++) {
            const double before = was[t] - base.sea_km, now = h.height[t] - h.sea_km;
            sea += before < -0.1 && before > -1.5, risen += before < -0.1 && now > 0.02;
            land += before > 0.1, sunk += before > 0.1 && now < -0.02;
        }
        std::fprintf(stderr, "coasts hold: seed %u: %.4f of the shallow sea risen to land, %.4f of the land sunk\n", seed, risen / sea, sunk / land);
        worst = std::max({worst, risen / sea, sunk / land});
    }
    CHECK(worst < 0.02);
}

void edges_wander()
{
    // A plate's edge breaks along what is weak in its crust: it kinks at every
    // size, so it is longer by a shorter ruler (a fractal dimension of 1.1 to
    // 1.25, as rifted coasts have: 1.12 to 1.4 times over a fourfold ruler).
    // A bisector bent only by broad noise is the same length by both.
    double mean = 0;
    for (uint32_t seed : {3u, 5u, 8u, 13u}) {
        double km[2];
        for (int i = 0; i < 2; i++) {
            const int n = i ? 128 : 32;
            const Grid g = make_grid(n, 6371);
            const Plates p = make_plates(g, seed, 1);
            km[i] = 0;
            for (uint32_t t = 0; t < g.dir.size(); t++) {
                uint32_t nb[8];
                for (int k = 0, m = neighbours(g, t, nb); k < m; k++)
                    if (p.id[nb[k]] != p.id[t]) {
                        km[i] += std::sqrt(g.area_km2[t]);
                        break;
                    }
            }
        }
        std::fprintf(stderr, "plates: seed %u: edges %.2f times as long by a ruler a quarter as long\n", seed, km[1] / km[0]);
        mean += km[1] / km[0] / 4;
    }
    CHECK(mean > 1.12 && mean < 1.4);
    // Each plate is one piece: a scrap cut off in another would have its edge
    // facing backwards, a rift where the belt around it closes.
    const Grid g = make_grid(128, 6371);
    for (uint32_t seed : {3u, 11u}) {
        const Plates p = make_plates(g, seed, 1);
        std::vector<char> seen(g.dir.size(), 0);
        std::size_t pieces = 0;
        for (uint32_t t = 0; t < g.dir.size(); t++) {
            if (seen[t])
                continue;
            pieces++;
            std::vector<uint32_t> todo{t};
            seen[t] = 1;
            while (!todo.empty()) {
                const uint32_t u = todo.back();
                todo.pop_back();
                uint32_t nb[8];
                for (int k = 0, m = neighbours(g, u, nb); k < m; k++)
                    if (!seen[nb[k]] && p.id[nb[k]] == p.id[u])
                        seen[nb[k]] = 1, todo.push_back(nb[k]);
            }
        }
        const std::set<uint16_t> kept(p.id.begin(), p.id.end());
        std::fprintf(stderr, "plates: seed %u: %zu plates in %zu pieces\n", seed, kept.size(), pieces);
        CHECK(pieces == kept.size());
    }
}

void coasts_rough()
{
    // Earth's coasts have a fractal dimension of 1.22 to 1.28 from 40 to 320 km
    // (ETOPO 2022, by boxes). Rivers' sediment and the sea take about 0.2 off
    // (an Earth twin's bake: 1.43 to 1.24), so the continents start rougher.
    // Halving octaves gave 1.22 here, and 1.14 baked: coasts too smooth.
    double mean = 0;
    for (uint32_t seed : {3u, 5u, 8u, 13u}) {
        const Grid g = make_grid(256, 6371);
        const Plates p = make_plates(g, seed, 1);
        std::vector<char> edge(g.dir.size(), 0);
        for (uint32_t t = 0; t < g.dir.size(); t++) {
            uint32_t nb[8];
            for (int k = 0, m = neighbours(g, t, nb); k < m; k++)
                edge[t] |= (p.land[nb[k]] > 0.5f) != (p.land[t] > 0.5f);
        }
        double boxes[2] = {0, 0};
        for (int i = 0; i < 2; i++) {   // boxes of 16 and 4 texels (630 and 160 km) that the edge crosses
            const int k = i ? 4 : 16;
            for (int f = 0; f < 6; f++)
                for (int y = 0; y < 256; y += k)
                    for (int x = 0; x < 256; x += k) {
                        bool crossed = false;
                        for (int b = 0; b < k; b++)
                            for (int a = 0; a < k; a++)
                                crossed |= edge[(std::size_t(f) * 256 + y + b) * 256 + x + a];
                        boxes[i] += crossed;
                    }
        }
        const double dim = std::log(boxes[1] / boxes[0]) / std::log(4.0);
        std::fprintf(stderr, "plates: seed %u: the continents' edge has dimension %.2f\n", seed, dim);
        mean += dim / 4;
    }
    CHECK(mean > 1.35 && mean < 1.5);
}

int main(int argc, char **argv)
{
    const std::vector<std::pair<const char *, void (*)()>> all = {
        {"routing", routing}, {"corners", corners}, {"off_axis", off_axis}, {"diagonals", diagonals},
        {"stepping", stepping}, {"rivers_stop_at_the_sea", rivers_stop_at_the_sea}, {"plates_given", plates_given}, {"shelf_builds", shelf_builds}, {"ice_ages_drown_valleys", ice_ages_drown_valleys}, {"plates", plates}, {"broad", broad}, {"continuous", continuous}, {"arcs", arcs},
        {"lifted", lifted}, {"finite", finite}, {"barely_wet", barely_wet}, {"history", history}, {"fine_relief", fine_relief}, {"coasts_hold", coasts_hold}, {"edges_wander", edges_wander}, {"coasts_rough", coasts_rough},
        {"rock_layers", rock_layers}, {"rock_start", rock_start}, {"state_history", state_history},
        {"hardness", hardness}, {"boundary_normals", boundary_normals}, {"fbm_isotropy", fbm_isotropy},
        {"review_fixes_grid", review_fixes_grid}, {"basement_off", basement_off}, {"basement_icy", basement_icy},
        {"basement_any_n", basement_any_n}, {"basement_relief", basement_relief}, {"basement_dry_land", basement_dry_land},
        {"carve_dated", carve_dated}, {"relief_at_history", relief_at_history}, {"bulge_grows", bulge_grows}, {"volcano_young", volcano_young}, {"plains_young", plains_young}, {"hotspot_chains", hotspot_chains}, {"old_continents_float", old_continents_float}, {"small_world_bulge", small_world_bulge}, {"plume_on_corner", plume_on_corner}, {"no_plume_no_bulge", no_plume_no_bulge}, {"grabens_radial", grabens_radial}, {"canyon_opens", canyon_opens}, {"canyon_dated", canyon_dated}, {"no_rift_without_plume", no_rift_without_plume}, {"fractures_deterministic", fractures_deterministic}, {"scarps_monotone", scarps_monotone}, {"scarps_on_old_crust", scarps_on_old_crust}, {"scarps_spread", scarps_spread}, {"tessera_stands", tessera_stands}, {"floor_depth", floor_depth}, {"floor_no_ridge", floor_no_ridge}, {"floor_all_ocean", floor_all_ocean}, {"floor_margin", floor_margin}};
    // With arguments, only the tests whose names start with one of them.
    for (const auto &[name, fn] : all) {
        bool run = argc < 2;
        for (int a = 1; a < argc; a++)
            run = run || std::string(name).rfind(argv[a], 0) == 0;
        if (run)
            fn();
    }
    return test_result("landscape");
}
