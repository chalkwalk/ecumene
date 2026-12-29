// Ice shaping the ground (src/rock/glacier.*). On the CPU, no GPU needed.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "check.hpp"
#include "rock/climate.hpp"
#include "rock/glacier.hpp"

using namespace ecumene;
using namespace ecumene::rock;

namespace {

constexpr int N = 96;

// A continent from the equator to the pole, a ridge along its middle meridian
// and valleys down its flanks; sea level 0.
std::vector<float> continent(const Grid &g)
{
    std::vector<float> h;
    for (const Vec3 &d : g.dir) {
        const double off = std::acos(std::clamp((d.x + d.y) / std::sqrt(2.0), -1.0, 1.0)), lon = std::atan2(-d.z, d.x);
        double z = off < 0.8 ? 2.5 * (1 - off / 0.8) + 0.4 * std::exp(-std::pow(lon / 0.15, 2)) : -3 * std::min((off - 0.8) / 0.1, 1.0);
        z += off < 0.8 ? 0.15 * std::sin(40 * d.y) : 0;
        h.push_back(float(z));
    }
    return h;
}

// Snow lasts down to the sea past 45 degrees, and higher and higher toward the equator.
IceAge earth(double warmer = 0)
{
    IceAge a;
    for (int b = 0; b < CLIMATE_BANDS; b++) {
        const double lat = std::abs(band_lat_deg(b));
        a.mean_k.push_back(296 - 0.55 * std::max(lat - 10, 0.0) + warmer);
        a.line_km.push_back((a.mean_k.back() - 273 + 3) / 6.5);
        a.snow_m.push_back(0.6);
    }
    return a;
}

void sizes()   // Aletsch and Jakobshavn
{
    CHECK_NEAR(glacier_width_km(0.1), 1.4, 0.3);
    CHECK_NEAR(glacier_width_km(30), 5.6, 1);
    CHECK_NEAR(glacier_thick_km(30), 1.1, 0.3);
}

void digs()
{
    const Grid g = make_grid(N, 6371);
    std::vector<float> h = continent(g), loose(h.size(), 0.0f);
    const std::vector<float> was = h;
    const IceAge age = earth();
    const Glaciers i = glaciate(g, h, loose, age, 0);
    std::fprintf(stderr, "glacier: ice over %.2f of the land, %.0f km3 dug, %.0f laid down, %.0f to sea\n", i.ice_share, i.dug_km3, i.laid_km3, i.to_sea_km3);
    CHECK(i.dug_km3 > 0 && i.ice_share > 0.1 && i.ice_share < 0.9);
    // Rock dug is laid down or gone to sea.
    CHECK_NEAR((i.laid_km3 + i.to_sea_km3) / std::max(i.dug_km3, 1e-9), 1, 1e-3);
    // Drift lies in broad sheets, a few hundred metres at its deepest, not in walls down the ice's lines.
    const double piled = *std::max_element(i.laid_km.begin(), i.laid_km.end());
    std::fprintf(stderr, "glacier: drift %.2f km at its deepest\n", piled);
    CHECK(piled > 0 && piled < 0.4);
    double lies = 0;
    for (std::size_t t = 0; t < h.size(); t++)
        lies += double(i.laid_km[t]) * g.area_km2[t];
    CHECK_NEAR(lies / std::max(i.laid_km3, 1e-9), 1, 1e-3);
    const double fullest = *std::max_element(i.flux_km3.begin(), i.flux_km3.end());
    double drowned = 0, warm = 0, deepest = 0, books = 0;
    for (std::size_t t = 0; t < h.size(); t++) {
        const double lat = std::abs(std::asin(g.dir[t].y)) * 180 / M_PI;
        drowned += was[t] > 0 && h[t] < 0 ? g.area_km2[t] : 0;
        warm += lat < 15 && was[t] < 1.5 ? i.dug_km[t] : 0;
        deepest = std::max(deepest, double(i.dug_km[t]) / (2 * glacier_thick_km(fullest)));
        books += std::abs(double(h[t]) - was[t] - i.laid_km[t] + i.dug_km[t]);
    }
    std::fprintf(stderr, "glacier: %.0f km2 of land drowned, deepest %.2f of its limit\n", drowned, deepest);
    CHECK(drowned > 0);       // fjords
    CHECK(warm == 0);
    CHECK(deepest <= 1.0001);
    CHECK(books / double(h.size()) < 1e-5);
}

// no_more_than_the_water: ice can't outweigh the world's water: a nearly dry
// world's stands on its coldest ground alone.
void bounded()
{
    const Grid g = make_grid(N, 6371);
    auto run = [&](double most) {
        std::vector<float> h = continent(g), loose(h.size(), 0.0f);
        return glaciate(g, h, loose, earth(), 0, {}, most);
    };
    const Glaciers all = run(1e30), some = run(0.25 * all.ice_km3), plenty = run(2 * all.ice_km3), none = run(0);
    std::fprintf(stderr, "glacier: %.0f km3 of ice over %.2f of the land; held to a quarter, %.0f over %.2f\n", all.ice_km3, all.ice_share, some.ice_km3, some.ice_share);
    CHECK(all.ice_km3 > 0 && plenty.dug_km == all.dug_km);
    CHECK(some.ice_km3 <= 0.25 * all.ice_km3 && some.ice_km3 > 0.1 * all.ice_km3 && some.ice_share < all.ice_share);
    CHECK(none.dug_km3 == 0);
}

// Between valley walls ice cuts a trough; over a plain it spreads and scours
// broadly, and deeper where the rock is soft.
void plains()
{
    const Grid g = make_grid(192, 6371);
    auto rough = [&](bool hills, const std::vector<float> &soft) {
        std::vector<float> h;
        for (const Vec3 &d : g.dir) {
            const double lat = std::asin(d.y) * 180 / M_PI;
            double z = lat > 50 ? 0.3 + 0.01 * (lat - 50) : -3;
            if (hills && lat > 50)
                z += 0.8 * (1 + std::sin(24 * std::atan2(d.z, d.x)));   // valleys run down from the pole
            h.push_back(float(z));
        }
        std::vector<float> loose(h.size(), 0.0f);
        const Glaciers i = glaciate(g, h, loose, earth(), 0, soft);
        // How sharply the digging varies from each place to the next, over its mean.
        double step = 0, mean = 0, with = 0, without = 0;
        for (uint32_t t = 0; t < h.size(); t++)
            if (std::asin(g.dir[t].y) * 180 / M_PI > 55 && std::asin(g.dir[t].y) * 180 / M_PI < 75) {
                uint32_t nb[8];
                const int m = neighbours(g, t, nb);
                for (int k = 0; k < m; k++)
                    step += std::abs(double(i.dug_km[t]) - i.dug_km[nb[k]]) / m;
                mean += i.dug_km[t];
                (g.dir[t].x > 0 ? with : without) += i.dug_km[t];
            }
        std::fprintf(stderr, "glacier: %s, digging varies by %.2f of its mean; softer side over harder %.2f\n", hills ? "valleys" : "a plain", step / mean, with / without);
        return std::pair<double, double>{step / mean, with / without};
    };
    CHECK(rough(true, {}).first > 3 * rough(false, {}).first);
    std::vector<float> soft;
    for (const Vec3 &d : g.dir)
        soft.push_back(d.x > 0 ? 2.0f : 1.0f);
    CHECK(rough(false, soft).second > 1.5);
}

// No ice where it is warm, and none that slides where its bed is frozen.
void none()
{
    const Grid g = make_grid(32, 6371);
    for (double warmer : {40.0, -90.0}) {
        std::vector<float> h = continent(g), loose(h.size(), 0.0f);
        const std::vector<float> was = h;
        const Glaciers i = glaciate(g, h, loose, earth(warmer), 0);
        std::fprintf(stderr, "glacier: %+.0f K, ice over %.2f, %.0f km3 dug\n", warmer, i.ice_share, i.dug_km3);
        CHECK(i.dug_km3 < 1);
        CHECK(h == was || i.dug_km3 > 0);
        CHECK((i.ice_share > 0.9) == (warmer < 0));
    }
}

// The climate's own ice age: a snow line near 5 km in the tropics and 1 to 3 at 45
// degrees (Earth's last: ~4 and ~1.5), down to the sea by the poles.
void lines()
{
    ClimateInput in;
    in.land.assign(CLIMATE_BANDS, 0.3);
    in.mean_k -= ICE_AGE_COOLING_K;
    const ClimateBands c = run_climate(in);
    auto at = [&](double lat) { return c.snow_line_km.empty() ? -99.0 : double(c.snow_line_km[std::size_t(climate_band(std::sin(lat * M_PI / 180)))]); };
    std::fprintf(stderr, "glacier: snow lasts over %.1f km at 5 degrees, %.1f at 45, %.1f at 75\n", at(5), at(45), at(75));
    CHECK(at(5) > 3 && at(5) < 6);
    CHECK(at(45) > 0.7 && at(45) < 3.2);
    CHECK(at(75) < 0.5);
}

}   // namespace

int main()
{
    sizes();
    digs();
    bounded();
    plains();
    none();
    lines();
    return test_result("glacier");
}
