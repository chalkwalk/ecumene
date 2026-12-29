// Sand on the wind (src/rock/sand.*). On the CPU, no GPU needed.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

#include "check.hpp"
#include "core/cube.hpp"
#include "rock/sand.hpp"

using namespace ecumene;
using namespace ecumene::rock;

namespace {

std::vector<float> field(int n, const std::function<double(const Vec3 &)> &f)
{
    std::vector<float> v;
    for (int k = 0; k < 6; k++)
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++)
                v.push_back(float(f(cube_texel_direction(k, i, j, n))));
    return v;
}

// The mean of `v` over the sphere where `in` says, and that place's share of the sphere.
double mean(const std::vector<float> &v, int n, const std::function<bool(const Vec3 &)> &in, double *share = nullptr)
{
    double s = 0, w = 0;
    std::size_t t = 0;
    for (int k = 0; k < 6; k++)
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++, t++)
                if (in(cube_texel_direction(k, i, j, n))) {
                    const double a = cube_texel_solid_angle(i, j, n);
                    s += a * v[t], w += a;
                }
    if (share)
        *share = w / (4 * M_PI);
    return w > 0 ? s / w : 0;
}

double lat(const Vec3 &d) { return std::asin(std::clamp(d.y, -1.0, 1.0)) * 180 / M_PI; }
double apart(const Vec3 &a, const Vec3 &b) { return std::acos(std::clamp(a.x * b.x + a.y * b.y + a.z * b.z, -1.0, 1.0)) * 180 / M_PI; }

SandInput dry(int n)
{
    SandInput in;
    in.n = n;
    return in;
}

// Shear speeds: Earth ~0.2 m/s (Kok et al. 2012), Mars's splash-kept ~0.15-0.4, Titan ~0.04-0.06.
void thresholds()
{
    const double earth = sand_threshold_ms(9.81, 1.2, 2650), mars = sand_threshold_ms(3.71, 0.015, 2900), titan = sand_threshold_ms(1.35, 5.4, 1000);
    std::fprintf(stderr, "sand: kept moving from %.3f m/s on Earth, %.3f on Mars, %.3f on Titan\n", earth, mars, titan);
    CHECK_NEAR(earth, 0.2, 0.05);
    CHECK(mars > 0.1 && mars < 0.5);
    CHECK_NEAR(titan, 0.045, 0.02);
}

// Earth's deserts carry 16 to 31 m2 a year where the wind is middling (200 to 400
// of Fryberger 1978's units, 450 of them 35 m2); a dune field on Mars a few (Bridges et al. 2012).
void fluxes()
{
    const double earth = run_sand(dry(32)).flux_m2_yr;
    SandInput in = dry(32);
    in.radius_km = 3390, in.gravity = 3.71, in.air_kg_m3 = 0.0153, in.wind_ms = 13;
    const double mars = run_sand(in).flux_m2_yr;
    std::fprintf(stderr, "sand: %.1f m2 a year on Earth, %.1f on Mars\n", earth, mars);
    CHECK(earth > 12 && earth < 35);
    CHECK(mars > 0.5 && mars < 15);
}

// None is made or lost but to the sea.
void kept()
{
    SandInput in = dry(32);
    in.sea = field(32, [](const Vec3 &d) { return d.x > 0.5 ? 1.0 : 0.0; });
    in.made_m = field(32, [](const Vec3 &d) { return d.x > 0.5 ? 0.0 : 2.0; });
    const SandMap m = run_sand(in);
    std::fprintf(stderr, "sand: %.0f km3 made, %.0f lying, %.0f in the sea\n", m.made_km3, m.lying_km3, m.drowned_km3);
    CHECK(m.made_km3 > 0 && m.drowned_km3 > 0.01 * m.made_km3);
    CHECK_NEAR((m.lying_km3 + m.drowned_km3) / m.made_km3, 1, 1e-4);
}

// A coast swallows what blows into its water, not the sand lying on its land.
void coasts()
{
    SandInput in = dry(32);
    in.wind_ms = 4;   // hardly any of it moves
    in.sea = field(32, [](const Vec3 &) { return 0.1; });
    const SandMap m = run_sand(in);
    std::fprintf(stderr, "sand: in a light wind, %.2f of it lost to small lakes\n", m.drowned_km3 / m.made_km3);
    CHECK(m.drowned_km3 < 0.2 * m.made_km3);
}

// Trades meet at the equator and part from the Hadley cells' edges.
void gathers()
{
    SandInput in = dry(64);
    in.obliquity_deg = 0;
    const SandMap m = run_sand(in);
    const double meet = mean(m.sand_m, 64, [](const Vec3 &d) { return std::abs(lat(d)) < 5; });
    const double part = mean(m.sand_m, 64, [](const Vec3 &d) { return std::abs(std::abs(lat(d)) - 27) < 5; });
    std::fprintf(stderr, "sand: %.2f m where the trades meet, %.2f where they part\n", meet, part);
    CHECK(meet > 2 * part);
    // On a locked world the wind blows in to noon.
    in.locked = true;
    const SandMap l = run_sand(in);
    const double noon = mean(l.sand_m, 64, [](const Vec3 &d) { return d.x > 0.9; }), edge = mean(l.sand_m, 64, [](const Vec3 &d) { return std::abs(d.x) < 0.2; });
    std::fprintf(stderr, "sand: locked, %.2f m at noon, %.2f at the edge of night\n", noon, edge);
    CHECK(noon > 2 * edge);
}

// A deep basin in the trades' way keeps it; a plateau doesn't.
void basins_fill()
{
    SandInput in = dry(64);
    const double a = 17 * M_PI / 180;
    const Vec3 low{std::cos(a), std::sin(a), 0}, high{-std::cos(a), std::sin(a), 0};
    in.height_km = field(64, [&](const Vec3 &d) { return apart(d, low) < 9 ? -1.5 : apart(d, high) < 9 ? 1.5 : 0.0; });
    const SandMap m = run_sand(in);
    const double in_low = mean(m.sand_m, 64, [&](const Vec3 &d) { return apart(d, low) < 8; }), on_high = mean(m.sand_m, 64, [&](const Vec3 &d) { return apart(d, high) < 8; });
    std::fprintf(stderr, "sand: %.2f m in a basin, %.2f on a plateau\n", in_low, on_high);
    CHECK(in_low > 3 * on_high);
    CHECK(mean(m.swept, 64, [&](const Vec3 &d) { return apart(d, high) < 8; }) > mean(m.swept, 64, [&](const Vec3 &d) { return apart(d, low) < 8; }));
}

// Nothing under plants, water or ice, nor without air to move it.
void none()
{
    SandInput in = dry(32);
    in.loose = field(32, [](const Vec3 &) { return 0.0; });
    CHECK(mean(run_sand(in).cover, 32, [](const Vec3 &) { return true; }) == 0);
    in = dry(32);
    in.air_kg_m3 = 0, in.wind_ms = 0;
    const SandMap m = run_sand(in);
    CHECK(mean(m.cover, 32, [](const Vec3 &) { return true; }) == 0 && mean(m.swept, 32, [](const Vec3 &) { return true; }) == 0);
}

// The grid is not the answer: coarse and fine agree, region by region.
void same_at_any_grid()
{
    auto run = [](int n) {
        SandInput in = dry(n);
        in.height_km = field(n, [](const Vec3 &d) { return 0.8 * std::sin(5 * d.x + 1) * std::sin(6 * d.y) * std::sin(5 * d.z + 2); });
        in.loose = field(n, [](const Vec3 &d) { return std::clamp(0.5 + 2 * std::sin(3 * d.z), 0.0, 1.0); });
        return run_sand(in);
    };
    const SandMap a = run(64), b = run(128);
    double sab = 0, saa = 0, sbb = 0, sa = 0, sb = 0;
    const int M = 16;
    std::vector<double> ca(6 * M * M, 0.0), cb = ca;
    for (int k = 0; k < 6; k++)
        for (int j = 0; j < 128; j++)
            for (int i = 0; i < 128; i++) {
                const std::size_t to = std::size_t((k * M + j / 8) * M + i / 8);
                cb[to] += b.cover[std::size_t((k * 128 + j) * 128 + i)] / 64.0;
                ca[to] += a.cover[std::size_t((k * 64 + j / 2) * 64 + i / 2)] / 64.0;
            }
    const double c = double(ca.size());
    for (std::size_t t = 0; t < ca.size(); t++)
        sa += ca[t] / c, sb += cb[t] / c, sab += ca[t] * cb[t] / c, saa += ca[t] * ca[t] / c, sbb += cb[t] * cb[t] / c;
    const double r = (sab - sa * sb) / std::sqrt(std::max((saa - sa * sa) * (sbb - sb * sb), 1e-30));
    std::fprintf(stderr, "sand: cover %.3f at 64 and %.3f at 128, alike %.3f\n", sa, sb, r);
    CHECK(r > 0.95);
    CHECK(sa > 0.01 && std::abs(sa - sb) < 0.1 * sb);
}

// fallout_is_not_dunes: what falls from a haze lies as plain ground where no
// wind is strong enough to work it; sand worn from rock is sand all the same.
void fallout_is_not_dunes()
{
    SandInput in;
    in.n = 32, in.radius_km = 2575, in.gravity = 1.35, in.air_kg_m3 = 5.39, in.grain_kg_m3 = 1000, in.hadley_deg = 50, in.obliquity_deg = 26.7;
    in.made_m.assign(std::size_t(6) * 32 * 32, 3.5f), in.myr = 100;
    auto cover = [&](double wind, bool fallout) {
        in.wind_ms = wind, in.fallout = fallout;
        const SandMap m = run_sand(in);
        double sum = 0;
        for (float x : m.cover)
            sum += x / double(m.cover.size());
        return sum;
    };
    const double still = cover(0.9, true), still_sand = cover(0.9, false), windy = cover(2.5, true), windy_sand = cover(2.5, false);
    std::fprintf(stderr, "sand: a haze's, under dunes: %.3f in still air (sand would be %.3f), %.3f in wind (%.3f)\n", still, still_sand, windy, windy_sand);
    CHECK(still < 0.02 && still_sand > 0.2);
    CHECK(windy > 0.8 * windy_sand && windy_sand > 0.03);
}

}   // namespace

int main()
{
    thresholds();
    fluxes();
    kept();
    coasts();
    gathers();
    basins_fill();
    none();
    same_at_any_grid();
    fallout_is_not_dunes();
    return test_result("sand");
}
