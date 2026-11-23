// The landscape's grid, routing and time step (src/rock/landscape.cpp), on the
// CPU: no GPU needed.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "check.hpp"
#include "core/cube.hpp"
#include "rock/landscape.hpp"
#include "rock/plates.hpp"

using namespace ecumene;
using namespace ecumene::rock;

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

// The share of land whose steepest gradient is under 0.1 x the median sloping one.
double flat_share(const Grid &g, const std::vector<float> &h, double sea)
{
    std::vector<double> grad;
    std::size_t land = 0, flat = 0;
    std::vector<double> all;
    for (uint32_t t = 0; t < h.size(); t++) {
        if (h[t] <= sea)
            continue;
        uint32_t nb[8];
        int k = neighbours(g, t, nb);
        double m = 0;
        for (int i = 0; i < k; i++)
            m = std::max(m, std::abs(double(h[t]) - h[nb[i]]) / chord_km(g, t, nb[i]));
        all.push_back(m);
        if (m > 0)
            grad.push_back(m);
    }
    if (grad.empty())
        return 1;
    std::sort(grad.begin(), grad.end());
    double med = grad[grad.size() / 2];
    for (double m : all) {
        land++;
        flat += m < 0.1 * med;
    }
    return double(flat) / double(land);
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
    {
        double share[2];
        for (int k = 0; k < 2; k++) {
            Polar w = polar(32, 6371, 0.5);
            for (int s = 0; s < 300; s++) {
                Routing r = route(w.g, w.h, w.rain, 0);
                step(w.g, w.h, w.sed, w.uplift, w.erod, w.rain, rates(k, 20), r);
            }
            share[k] = flat_share(w.g, w.h, 0);
        }
        std::fprintf(stderr, "landscape: flat share %.3f without deposition, %.3f with\n", share[0], share[1]);
        CHECK(share[1] > share[0]);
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

}   // namespace

int main()
{
    routing();
    corners();
    diagonals();
    stepping();
    plates();
    return test_result("landscape");
}
