// What a rocky world's surface shows, each part quick and run on its own
// (test_look WORLDS PART): the monsoon's reach, a locked world's ice edge, an
// old sea's salt, the deep sea's colour. The long bakes are test_rocky's.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "check.hpp"
#include "core/bake.hpp"
#include "core/cube.hpp"
#include "core/gpu.hpp"
#include "core/world.hpp"
#include "rock/locked_air.hpp"
#include "rock/rocky.hpp"
#include "rock/stamps.hpp"
#include "rock/weather.hpp"
#include "rock/climate.hpp"

using namespace ecumene;

namespace {

using rock::History;

double dot(const Vec3 &a, const Vec3 &b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
double lat_deg(const Vec3 &d) { return std::asin(std::clamp(d.y, -1.0, 1.0)) * 180 / M_PI; }
double lon_deg(const Vec3 &d) { return std::atan2(d.x, d.z) * 180 / M_PI; }

template <class F> void each_texel(int n, F &&f)
{
    for (int face = 0, t = 0; face < 6; face++)
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++, t++)
                f(std::size_t(t), cube_texel_direction(face, i, j, n), cube_texel_solid_angle(i, j, n));
}

// small_seas_are_seas: a dry world's one sea is as dark and smooth as any
// other, not half its bed's; dark rock stays dark on a bright world; and its
// land is the colour of soil.
void small_seas(Device &device, const std::string &worlds)
{
    const int n = 64;
    const BakedWorld arid = bake_world(device, load_world(worlds + "/catalogue/desert.toml"), n);
    double small_sea = 0, small_rough = 0, sea_light = 0, all = 0;
    std::vector<double> land, redness;
    each_texel(n, [&](std::size_t t, const Vec3 &, double w) {
        const double lum = 0.2126 * arid.albedo[t * 4] + 0.7152 * arid.albedo[t * 4 + 1] + 0.0722 * arid.albedo[t * 4 + 2];
        all += w;
        if (arid.detail2[t * 4 + 1] > 0.95)
            small_sea += w, small_rough += w * arid.orm[t * 4 + 1], sea_light += w * lum;
        else if (arid.detail2[t * 4 + 1] < 0.05)
            land.push_back(lum), redness.push_back(arid.albedo[t * 4] / arid.albedo[t * 4 + 2]);
    });
    std::sort(land.begin(), land.end());
    std::sort(redness.begin(), redness.end());
    // Under air its ground is soil, however little water there is: sand and red
    // earth (2.2 and 4.4 times as red as blue), not a moon's grey rock.
    std::fprintf(stderr, "materials: a desert's land is %.2f times as red as blue\n", redness[redness.size() / 2]);
    CHECK(redness[redness.size() / 2] > 1.8);
    std::fprintf(stderr, "materials: a desert's sea over %.3f of it (%.3f by its level), roughness %.2f, albedo %.3f; its land from %.3f to %.3f\n",
                 small_sea / all, arid.sea_share, small_rough / small_sea, sea_light / small_sea, land[land.size() / 20], land[land.size() * 19 / 20]);
    CHECK(small_sea / all > 0.6 * arid.sea_share);
    CHECK(small_rough / small_sea < 0.55 && sea_light / small_sea < 0.15);
}

// materials: roughness, metal, clear coat and film are what the ground is made of.
void materials(Device &device, const std::string &worlds)
{
    const int n = 64;
    // A sea seen from orbit is as rough as its waves' slopes (Cox and Munk 1954:
    // mean square slope 0.003 + 0.00512 U, 0.38 to 0.5 for winds of 3 to 11 m/s),
    // and is its own surface, not a coat on another; wet ground wears one.
    const BakedWorld earth = bake_world(device, load_world(worlds + "/rocky/earth.toml"), n);
    CHECK(earth.coat.size() == earth.albedo.size());
    double sea = 0, rough = 0, sea_coat = 0, land_coat = 0;
    for (std::size_t t = 0; t < earth.albedo.size() / 4 && !earth.coat.empty(); t++) {
        if (earth.detail2[t * 4 + 1] > 0.95)
            sea++, rough += earth.orm[t * 4 + 1], sea_coat += earth.coat[t * 4];
        else if (earth.detail2[t * 4 + 1] < 0.05)
            land_coat = std::max(land_coat, double(earth.coat[t * 4]));
        CHECK(earth.orm[t * 4 + 2] == 0);
    }
    std::fprintf(stderr, "materials: the sea's roughness %.3f, its coat %.3f; land's most %.2f\n", rough / sea, sea_coat / sea, land_coat);
    CHECK(rough / sea > 0.36 && rough / sea < 0.52);
    CHECK(sea_coat / sea < 0.02 && land_coat > 0.1);

    // Clear ice is a smooth coat over a rougher body; dry dust has none.
    const BakedWorld ice = bake_world(device, load_world(worlds + "/rocky/europa.toml"), n);
    double coat = 0, gloss = 0;
    for (std::size_t t = 0; t < ice.coat.size() / 4; t++)
        coat += ice.coat[t * 4], gloss += ice.coat[t * 4] * ice.coat[t * 4 + 1];
    std::fprintf(stderr, "materials: ice's coat %.2f, of roughness %.2f\n", coat / double(ice.albedo.size() / 4), gloss / std::max(coat, 1e-9));
    CHECK(coat / double(ice.albedo.size() / 4) > 0.3 && gloss / coat < 0.3);
    World moon = load_world(worlds + "/rocky/moon.toml");
    const BakedWorld dry = bake_world(device, moon, n);
    CHECK(dry.coat.empty());

    // Bare metal: as much as asked for, iron's own colour where it lies, and the
    // ground between as bright as it was. A film shows on it, and only when asked.
    moon.numbers["rock.metal"] = 0.5;
    moon.numbers["rock.film"] = 0.8;
    const BakedWorld iron = bake_world(device, moon, n);
    double share = 0, bright = 0, metal_n = 0, ground = 0, ground_n = 0, film = 0, thin = 1, thick = 0;
    const std::size_t texels = iron.albedo.size() / 4;
    CHECK(iron.coat.size() == iron.albedo.size());
    for (std::size_t t = 0; t < texels && !iron.coat.empty(); t++) {
        const double m = iron.orm[t * 4 + 2], g = iron.albedo[t * 4 + 1];
        share += m / double(texels);
        if (m > 0.95)
            metal_n++, bright += g, film += iron.coat[t * 4 + 2], thin = std::min(thin, double(iron.coat[t * 4 + 3])), thick = std::max(thick, double(iron.coat[t * 4 + 3]));
        else if (m < 0.02)
            ground_n++, ground += g;
    }
    std::fprintf(stderr, "materials: metal over %.2f, its reflectance %.2f, the ground's %.3f; film %.2f, %.0f to %.0f nm\n", share, bright / metal_n,
                 ground / ground_n, film / metal_n, 1000 * thin, 1000 * thick);
    CHECK(share > 0.35 && share < 0.65);
    CHECK(bright / metal_n > 0.35 && bright / metal_n < 0.62);   // iron 0.57 clean (Johnson and Christy 1974), less where worn
    CHECK(ground / ground_n > 0.06 && ground / ground_n < 0.2);
    CHECK(film / metal_n > 0.4 && thin > 0.05 && thick < 0.9 && thick - thin > 0.2);
}

// old_ground_is_rough: the Moon's slopes along a track, against LOLA's map of
// them (Rosenburg et al. 2011, MAS_560M_16): the far side's highlands 4.5 degrees
// in the median over 560 m, which their Hurst exponent, 0.95, makes ~4.1 over a
// texel here; the maria 0.3 to 0.6. Young ground has had no time to be worn so.
void slopes(Device &device, const std::string &worlds)
{
    const int n = 512;
    const World w = load_world(worlds + "/rocky/moon.toml");
    rock::RockyStats st;
    rock::RockyDescription d = rocky_description(w);
    auto median = [&](const BakedWorld &b, int flooded) {
        std::vector<double> s;
        const double km = 1737 * M_PI / 2 / n;
        for (int f = 0; f < 6; f++)
            for (int j = n / 8; j < 7 * n / 8; j++)
                for (int i = n / 8; i < 7 * n / 8; i++) {
                    const std::size_t t = std::size_t((f * n + j) * n + i);
                    if (flooded < 0 || (st.flooded[t] == flooded && st.flooded[t + 1] == flooded))
                        s.push_back(std::atan(std::abs(b.height[t * 4 + 4] - b.height[t * 4]) / 1000 / km) * 180 / M_PI);
                }
        std::nth_element(s.begin(), s.begin() + long(s.size() / 2), s.end());
        return s[s.size() / 2];
    };
    const BakedWorld moon = rock::bake_rocky(device, d, n, &st);
    const double high = median(moon, 0), mare = median(moon, 1);
    d.values["surface_age_gyr"] = 0.05;
    d.values["volcanism"] = 0;
    const double young = median(rock::bake_rocky(device, d, n, &st), -1);
    std::fprintf(stderr, "slopes: the Moon's highlands %.2f degrees, its maria %.2f; at 50 Myr old %.2f\n", high, mare, young);
    CHECK(high > 3 && high < 5.2);
    CHECK(mare > 0.25 && mare < 0.7);   // LOLA's maria: 0.3 to 0.6 at a few km
    CHECK(young < 0.35 * high);
}

// monsoon_no_meridian_step: land north of 12 N, and south of it only east of
// the meridian 0. The sea to the south-west draws the monsoon in over the land
// near the corner too, so its rain fades over degrees of longitude, not a texel.
void monsoon(Device &device)
{
    const int n = 256;
    const std::size_t texels = std::size_t(6) * n * n;
    std::vector<float> h(texels);
    each_texel(n, [&](std::size_t t, const Vec3 &d, double) {
        h[t] = lat_deg(d) > 12 || lon_deg(d) > 0 ? 0.5f : -3.0f;
    });
    Buffer height(device, texels * 4), near_sea(device, texels * 4), basins(device, texels * 4), flood(device, texels * 16), climate(device, texels * 16), steady(device, 6 * 4 * 16);
    struct {
        float sea, hadley, gyre, locked;
    } u = {0, 30, 0, 0};
    Kernel::Layout layout;
    layout.read_buffers = 4;
    layout.buffers = 2;
    layout.uniforms = 1;
    Kernel kernel(device, "rock_moisture", layout);
    Bindings b;
    b.read_buffers = {&height, &near_sea, &basins, &steady};
    b.buffers = {&flood, &climate};
    b.uniforms = {{&u, sizeof u}};
    auto run = [&](const std::vector<float> &ground) {
        height.upload(ground);
        near_sea.upload(rock::detail::moisture_sea(ground, n, 0, rock::detail::MOISTURE_STEP_RAD));
        basins.upload(rock::detail::moisture_sea(ground, n, 0, rock::detail::BASIN_LAND_RAD));
        kernel.run_all_faces(b, n);
    };
    run(h);
    const std::vector<float> c = climate.read<float>();
    // Along 20 N: the monsoon's rain by degree of longitude.
    std::vector<double> sum(60, 0), count(60, 0);
    each_texel(n, [&](std::size_t t, const Vec3 &d, double) {
        const double lon = lon_deg(d) + 30;
        if (std::abs(lat_deg(d) - 20) < 1 && lon >= 0 && lon < 60)
            sum[std::size_t(lon)] += c[t * 4 + 2], count[std::size_t(lon)]++;
    });
    double lo = 1e9, hi = -1e9, step = 0;
    for (std::size_t k = 0; k < 60; k++) {
        const double v = sum[k] / count[k];
        lo = std::min(lo, v), hi = std::max(hi, v);
        if (k)
            step = std::max(step, std::abs(v - sum[k - 1] / count[k - 1]));
    }
    std::fprintf(stderr, "monsoon: %.3f to %.3f, largest step a degree %.3f\n", lo, hi, step);
    CHECK(hi > 0.2 && lo < 0.05);
    CHECK(step < 0.2 * (hi - lo));
    // moisture_no_comb: inland of a straight coast lying across the wind the
    // air dries evenly, with no stripes where the steps along the wind fall.
    each_texel(n, [&](std::size_t t, const Vec3 &d, double) {
        h[t] = lon_deg(d) + 0.4 * lat_deg(d) > 0 ? 0.5f : -3.0f;
    });
    run(h);
    const std::vector<float> m = flood.read<float>();
    double bumps = 0, count_ = 0;
    for (int j = 1; j + 1 < n; j++)
        for (int i = 1; i + 1 < n; i++) {
            const Vec3 d = cube_texel_direction(4, i, j, n);
            const double in = std::abs(lon_deg(d) + 0.4 * lat_deg(d));
            if (std::abs(lat_deg(d)) > 40 || in < 3 || in > 20)
                continue;
            const std::size_t t = std::size_t((4 * n + j) * n + i);
            bumps += std::abs(m[t * 4] - 0.5 * (m[(t - 1) * 4] + m[(t + 1) * 4])), count_++;
        }
    std::fprintf(stderr, "monsoon: moisture off its neighbours' mean by %.5f\n", bumps / count_);
    CHECK(bumps / count_ < 0.003);   // points counted wet or dry: 0.0037
    // summer_wets_the_east: a continent in the westerlies, sea on its equator's side.
    // Its east is wet inland, from the summer's flow round the ocean high's western
    // flank (the eastern United States), its middle drier; alike in both hemispheres.
    each_texel(n, [&](std::size_t t, const Vec3 &d, double) {
        h[t] = std::abs(lon_deg(d)) < 50 && std::abs(lat_deg(d)) > 27 && std::abs(lat_deg(d)) < 75 ? 0.3f : -3.0f;
    });
    run(h);
    const std::vector<float> e = flood.read<float>();
    double east[2] = {}, middle[2] = {}, ne[2] = {}, nm[2] = {};
    each_texel(n, [&](std::size_t t, const Vec3 &d, double) {
        const double a = std::abs(lat_deg(d)), lon = lon_deg(d);
        const int s = lat_deg(d) < 0;
        if (std::abs(a - 38) < 2 && std::abs(lon - 38) < 3)
            east[s] += e[t * 4], ne[s]++;
        if (std::abs(a - 52) < 2 && std::abs(lon - 10) < 3)
            middle[s] += e[t * 4], nm[s]++;
    });
    for (int s = 0; s < 2; s++)
        east[s] /= ne[s], middle[s] /= nm[s];
    std::fprintf(stderr, "moisture: a continent's east at 38 deg %.2f (south %.2f), its middle at 52 %.2f (%.2f)\n", east[0], east[1], middle[0], middle[1]);
    CHECK(east[0] > 0.45 && east[0] > middle[0] + 0.2);   // 0.23 without the summer flow
    CHECK(std::abs(east[0] - east[1]) < 0.03);
    // no_comb_past_islands: a strip of land narrower than the steps, in the
    // westerlies' sea. Its lee is warmed and cooled evenly, however the steps fall on it.
    each_texel(n, [&](std::size_t t, const Vec3 &d, double) {
        h[t] = std::abs(lon_deg(d) + 0.4 * lat_deg(d) - 20) < 0.35 / std::cos(lat_deg(d) * M_PI / 180) ? 0.5f : -3.0f;
    });
    run(h);
    const std::vector<float> k = climate.read<float>();
    double rough = 0, among = 0;
    for (int j = 1; j + 1 < n; j++)
        for (int i = 1; i + 1 < n; i++) {
            const Vec3 d = cube_texel_direction(4, i, j, n);
            const double off = lon_deg(d) + 0.4 * lat_deg(d) - 20;
            if (std::abs(lat_deg(d)) < 32 || off < 2 || off > 25)
                continue;
            const std::size_t t = std::size_t((4 * n + j) * n + i);
            rough += std::abs(k[t * 4] - 0.5 * (k[(t - 1) * 4] + k[(t + 1) * 4])), among++;
        }
    std::fprintf(stderr, "monsoon: past a strip of land, warmth off its neighbours' mean by %.4f K\n", rough / among);
    CHECK(rough / among < 0.05);
    // no_comb_in_the_gyres: nor do the currents, with that strip and a
    // continent beyond it (the ice's edge at sea follows them).
    each_texel(n, [&](std::size_t t, const Vec3 &d, double) {
        const double off = lon_deg(d) + 0.4 * lat_deg(d) - 20;
        h[t] = std::abs(off) < 0.6 / std::cos(lat_deg(d) * M_PI / 180) || std::abs(lon_deg(d)) > 150 ? 0.5f : -3.0f;
    });
    u.gyre = 1;
    b.uniforms = {{&u, sizeof u}};
    run(h);
    const std::vector<float> w = climate.read<float>();
    double jump = 0, seen = 0;
    for (int j = 1; j + 1 < n; j++)
        for (int i = 1; i + 1 < n; i++) {
            const Vec3 d = cube_texel_direction(4, i, j, n);
            const double off = lon_deg(d) + 0.4 * lat_deg(d) - 20;
            if (lat_deg(d) < 32 || off < 3 || off > 25)
                continue;
            const std::size_t t = std::size_t((4 * n + j) * n + i);
            jump += std::abs(w[t * 4] - 0.5 * (w[(t - 1) * 4] + w[(t + 1) * 4])), seen++;
        }
    std::fprintf(stderr, "monsoon: with the gyres, warmth off its neighbours' mean by %.4f K\n", jump / seen);
    CHECK(jump / seen < 0.05);
    // locked_rain_from_the_wind: on a world with one face to its star the ground's wind comes from where the
    // wind aloft goes, and the shore it comes in over is the wet one; the rain is what that air was given.
    each_texel(n, [&](std::size_t t, const Vec3 &d, double) {
        h[t] = std::abs(lon_deg(d)) < 35 && std::abs(lat_deg(d)) < 50 ? 0.3f : -3.0f;
    });
    u.gyre = 0, u.locked = 2;
    b.uniforms = {{&u, sizeof u}};
    for (const float aloft : {8.0f, -8.0f}) {
        std::vector<float> blows(6 * 4 * 4);
        each_texel(2, [&](std::size_t t, const Vec3 &d, double) {
            const double cl = std::hypot(d.x, d.z);
            blows[t * 4] = float(aloft * d.z / cl), blows[t * 4 + 2] = float(-aloft * d.x / cl), blows[t * 4 + 3] = 0.7f;
        });
        steady.upload(blows);
        run(h);
        const std::vector<float> air = flood.read<float>(), given = climate.read<float>();
        double shore[2] = {}, of[2] = {}, off = 0;
        each_texel(n, [&](std::size_t t, const Vec3 &d, double) {
            off = std::max(off, std::abs(given[t * 4 + 3] - 0.7));
            if (std::abs(lat_deg(d)) < 25 && std::abs(std::abs(lon_deg(d)) - 27) < 4)
                shore[lon_deg(d) > 0] += air[t * 4], of[lon_deg(d) > 0]++;
        });
        const double west = shore[0] / of[0], east_ = shore[1] / of[1];
        std::fprintf(stderr, "moisture: locked, the wind aloft %s: %.2f inland of the west shore, %.2f of the east\n", aloft > 0 ? "eastward" : "westward", west, east_);
        CHECK((aloft > 0 ? east_ - west : west - east_) > 0.15);
        CHECK(off < 1e-4);
    }
}

// locked_ice_frays: an ocean world that keeps one face to its star has its
// ice edge near a circle round the noon point, frayed by the sea's eddies.
void locked(Device &device, const std::string &worlds)
{
    World w = load_world(worlds + "/twins/earth_twin.toml");
    w.numbers["composition.water"] = 6;   // the sea everywhere
    rock::RockyDescription d = rocky_description(w);
    d.values["tidally_locked"] = 1;
    d.values["insolation"] = 0.8;
    d.values["erosion"] = 0, d.values["continents"] = 0;   // no history to run: the sea hides it
    const int n = 128;
    rock::RockyStats st;
    const BakedWorld b = rock::bake_rocky(device, d, n, &st);
    double s = 0, s2 = 0, c = 0;
    each_texel(n, [&](std::size_t t, const Vec3 &v, double) {
        const double ice = b.detail[t * 4 + 2];
        if (ice > 0.4 && ice < 0.6) {
            const double a = std::acos(std::clamp(v.x, -1.0, 1.0)) * 180 / M_PI;
            s += a, s2 += a * a, c++;
        }
    });
    const double sd = std::sqrt(std::max(s2 / c - (s / c) * (s / c), 0.0));
    std::fprintf(stderr, "locked: ocean %.2f, ice edge at %.1f degrees from noon, spread %.2f (%.0f texels)\n",
                 st.ocean_share, s / c, sd, c);
    CHECK(c > 50);
    CHECK(sd > 1.5);
    // Its warm sea at noon is the bluest: plankton greens the cool water (that map's cold currents are a locked world's rain).
    double noon[2] = {}, cool[2] = {};
    each_texel(n, [&](std::size_t t, const Vec3 &v, double a) {
        if (b.detail2[t * 4 + 1] < 0.9 || b.detail[t * 4 + 2] > 0.01)
            return;
        double *at = v.x > 0.9 ? noon : v.x < 0.45 ? cool : nullptr;
        if (at)
            at[0] += a * b.albedo[t * 4 + 1], at[1] += a * b.albedo[t * 4 + 2];
    });
    std::fprintf(stderr, "locked: the sea's green over its blue %.3f at noon, %.3f where it is cool\n", noon[0] / noon[1], cool[0] / cool[1]);
    CHECK(noon[0] / noon[1] < 0.95 * cool[0] / cool[1]);
}

// locked_heat_by_spin: heat raised at noon spreads as waves the spin steers
// (Matsuno 1966; Gill 1980): a fast spinner's warm sea has a tongue east along
// the equator, a slow one's is round (Hu & Yang 2014's "lobster" and "eyeball").
void locked_shape(Device &device, const std::string &worlds)
{
    World w = load_world(worlds + "/twins/earth_twin.toml");
    w.numbers["composition.water"] = 6;
    rock::RockyDescription d = rocky_description(w);
    d.values["tidally_locked"] = 1, d.values["insolation"] = 0.8;
    d.values["erosion"] = 0, d.values["continents"] = 0;
    const int n = 128;
    auto east_less_west = [&](double hours) {   // how much farther the open sea reaches east of noon than west, at the equator
        d.values["rotation_h"] = hours;
        const BakedWorld b = rock::bake_rocky(device, d, n);
        double edge[2] = {0, 0}, count[2] = {0, 0};
        each_texel(n, [&](std::size_t t, const Vec3 &v, double) {
            const double ice = b.detail[t * 4 + 2];
            if (std::abs(lat_deg(v)) > 12 || ice < 0.3 || ice > 0.7)
                return;
            const double east = std::atan2(-v.z, v.x) * 180 / M_PI;
            edge[east < 0] += std::abs(east), count[east < 0]++;
        });
        return edge[0] / count[0] - edge[1] / count[1];
    };
    const double fast = east_less_west(4 * 24), slow = east_less_west(40 * 24);
    std::fprintf(stderr, "locked: the open sea reaches %.1f degrees farther east than west at a 4-day spin, %.1f at 40\n", fast, slow);
    CHECK(fast > 5);
    CHECK(std::abs(slow) < 3);
}

// waves_plane_rims: on a wet world a crater that struck the sea leaves no
// ring of islands: its rim is loose rock, and waves cut it down below their base.
void islands(Device &device, const std::string &worlds)
{
    World w = load_world(worlds + "/twins/earth_twin.toml");
    w.numbers["body.radius_km"] = 5120, w.numbers["body.gravity"] = 6.74, w.numbers["body.age_gyr"] = 6.5;
    w.numbers["composition.water"] = 1.06;   // a lid now: its floor is old and cratered
    rock::RockyStats st;
    History held;
    const int n = 256;
    rock::RockyDescription desc = rocky_description(w);
    desc.values["basement_continents"] = 0;   // nor ever plates: no continent, with its shelves, only the floor
    const BakedWorld b = rock::bake_rocky(device, desc, n, &st, false, &held);
    double rings = 0, land = 0, shoals = 0, sea = 0;
    // The sea's green over its surroundings': shallows are pale beside the deep.
    std::vector<float> green(b.albedo.size() / 4);
    for (std::size_t t = 0; t < green.size(); t++)
        green[t] = b.albedo[t * 4 + 1];
    const std::vector<float> round = box_faces(green, n, 17);
    each_texel(n, [&](std::size_t t, const Vec3 &, double a) {
        if (b.height[t * 4] / 1000 <= st.sea_level_km + 0.001) {
            // Pale over what the history left deep: a rim. (A shelf's pale water lies on its sediment.)
            sea += a, shoals += a * (green[t] > 1.5f * round[t] && held.height[t] < st.sea_level_km - 0.3);
            return;
        }
        land += a;
        rings += a * (held.height[t] < st.sea_level_km - 0.05);
    });
    std::fprintf(stderr, "islands: %.4f of the land is crater rims standing in the sea (ocean %.2f)\n", rings / land, st.ocean_share);
    CHECK(land > 0);
    CHECK(rings / land < 0.002);
    // Nor a ring of pale shallows: cut at the ice ages' low seas, and sunk since.
    std::fprintf(stderr, "islands: rims in the deep sea make pale shoals of %.4f of it\n", shoals / sea);
    CHECK(shoals / sea < 0.005);
}

// deep_sea_opaque: sunlight fades within ~200 m of water, so past a shelf the
// sea's colour says nothing of its floor (its plankton tint it by climate).
void deep_sea(Device &device, const std::string &worlds)
{
    World w = load_world(worlds + "/twins/earth_twin.toml");
    w.numbers["composition.water"] = 4;   // drowned land under open water
    rock::RockyDescription d = rocky_description(w);
    d.values["clouds"] = 0;
    const int n = 128;
    rock::RockyStats st;
    History held;
    const BakedWorld b = rock::bake_rocky(device, d, n, &st, false, &held);
    // Within a band of latitude, the colour over drowned heights against the abyss.
    double shallow = 0, ns = 0, deep = 0, nd = 0;
    each_texel(n, [&](std::size_t t, const Vec3 &v, double) {
        const double depth = st.sea_level_km - held.height[t];
        if (std::abs(lat_deg(v)) > 35 || b.detail[t * 4 + 2] > 0.01)
            return;
        const double blue = b.albedo[t * 4 + 2];
        if (depth > 0.6 && depth < 2)
            shallow += blue, ns++;
        if (depth > 4)
            deep += blue, nd++;
    });
    std::fprintf(stderr, "deep sea: blue %.4f at 0.6-2 km (%.0f texels), %.4f past 4 km (%.0f)\n", shallow / ns, ns,
                 deep / nd, nd);
    CHECK(ns > 100 && nd > 100);
    CHECK(std::abs(shallow / ns / (deep / nd) - 1) < 0.08);
}

// An old sea's bed: one body of water, from the broadest low.
void old_sea()
{
    const int n = 48;
    const std::size_t texels = std::size_t(6) * n * n;
    std::vector<float> h(texels), broad(texels);
    std::vector<double> area(texels);
    const Vec3 a{0, 0, 1}, b{0, 0, -1};
    each_texel(n, [&](std::size_t t, const Vec3 &d, double w) {
        const double A = std::acos(std::clamp(dot(d, a), -1.0, 1.0)), B = std::acos(std::clamp(dot(d, b), -1.0, 1.0));
        // A wide basin 2 km deep; far from it, a small pit as deep.
        h[t] = float(A < 0.6 ? -2 * (1 - A / 0.6) : B < 0.12 ? -2 * (1 - B / 0.12) : 0);
        broad[t] = float(A < 0.6 ? -1 : 0);
        area[t] = w;
    });
    const std::vector<float> depth = rock::detail::old_sea_depth(h, broad, area, n, 0.02);
    double held = 0, sphere = 0, pit = 0;
    each_texel(n, [&](std::size_t t, const Vec3 &d, double w) {
        held += w * depth[t], sphere += w;
        if (dot(d, b) > 0.9)
            pit = std::max(pit, double(depth[t]));
    });
    std::fprintf(stderr, "old sea: holds %.4f km (0.02 asked), %.3f km in a pit apart from it\n", held / sphere, pit);
    CHECK_NEAR(held / sphere, 0.02, 0.002);   // one_body_holds_the_water
    CHECK(pit == 0);                          // pits_apart_stay_dry
}

// Round Io's active vents lies what their plumes threw: dark ash close in, and
// pale frost in a ring further out, where the gas came down.
void plumes()
{
    rock::Fields f;
    f.n = 256;
    const std::size_t T = std::size_t(6) * 256 * 256;
    f.height.assign(T, 0.0f), f.marks.assign(T * 4, 0.0f), f.more.assign(T * 4, 0.0f);
    unsigned state = 7;
    rock::StampRandom rng;
    rng.uniform = [&] { return ((state = state * 1103515245u + 12345u) >> 8 & 0xffff) / 65536.0; };
    rng.normal = [&] { double sum = -6; for (int k = 0; k < 12; k++) sum += rng.uniform(); return sum; };
    const std::vector<rock::Vent> vents = rock::calderas(f, 200, rng);
    int ashy = 0, ringed = 0;
    for (const rock::Vent &v : vents) {
        std::vector<double> frost(40, 0), dark(40, 0), count(40, 0);   // by distance, in hundredths of a radian
        each_texel(256, [&](std::size_t t, const Vec3 &d, double) {
            const std::size_t b = std::size_t(100 * std::acos(std::clamp(dot(d, v.c), -1.0, 1.0)));
            if (b < 40)
                frost[b] += std::max(0.0f, -f.more[t * 4]), dark[b] += f.marks[t * 4 + 2], count[b]++;
        });
        for (std::size_t b = 0; b < 40; b++)
            frost[b] /= std::max(count[b], 1.0), dark[b] /= std::max(count[b], 1.0);
        if (dark[1] < 0.3)
            continue;
        ashy++;
        const std::size_t at = std::size_t(std::max_element(frost.begin(), frost.begin() + 25) - frost.begin());
        ringed += frost[at] > 0.2 && frost[at] > 1.5 * frost[0] && dark[at] < 0.5 * dark[1];
    }
    std::fprintf(stderr, "plumes: of %zu vents %d lie in ash, %d of those in a ring of frost\n", vents.size(), ashy, ringed);
    CHECK(ashy >= 4 && ashy <= 30);
    CHECK(ringed >= 0.7 * ashy);
}

// lava_finds_its_level: a basin's lava stands to one level against the ground
// as it is, so hills higher than it stay islands and it runs up no slope.
void mare()
{
    const int n = 96;
    const std::size_t texels = std::size_t(6) * n * n;
    std::vector<float> h(texels), marks(texels * 4), more(texels * 4), noise(texels * 4), buried;
    each_texel(n, [&](std::size_t t, const Vec3 &d, double) {
        const double r = std::acos(std::clamp(d.z, -1.0, 1.0));
        const double hill = std::exp(-(std::pow(d.x - 0.2, 2) + d.y * d.y) / (2 * 0.04 * 0.04));
        h[t] = float((r < 0.7 ? -3 * (1 - std::pow(r / 0.7, 2)) : 0) + (d.z > 0 ? 3 * hill : 0));
    });
    const std::vector<float> before = h;
    rock::detail::flood(h, marks, more, noise, n, 0.032, 0, &buried);
    // Its hill stands out of it as an island, and nowhere does it cut the ground down.
    double sheet = 0, top = 0, top_n = 0, cut = 0;
    each_texel(n, [&](std::size_t t, const Vec3 &d, double) {
        sheet += buried[t] > 0.99, cut = std::max(cut, double(before[t] - h[t]));
        if (d.z > 0 && std::hypot(d.x - 0.2, d.y) < 0.03)
            top += buried[t], top_n++;
    });
    std::fprintf(stderr, "mare: lava over %.0f texels; %.3f of the hilltop in it buried; the ground cut by %.2f km at most\n", sheet, top / top_n, cut);
    CHECK(sheet > 100);
    CHECK(top_n > 5 && top / top_n < 0.01);
    CHECK(cut < 0.1);

    // sea_keeps_its_coasts: such a flood is billions of years old, and rivers have
    // cut down to the sea ever since. So lava on a sea's floor leaves the sea where
    // it stood: raised, it drowned every valley into a spidery inlet (drawn world 12).
    {
        std::vector<float> wet(texels), m4(texels * 4);
        std::vector<double> area(texels);
        each_texel(n, [&](std::size_t t, const Vec3 &d, double a) {
            wet[t] = float(-2 + 2.5 * std::sin(2.1 * d.x + 0.4) * std::cos(2.7 * d.y) + 0.8 * std::sin(5 * d.z + 1)), area[t] = a;
        });
        const std::vector<float> bare = wet;
        const double sea = -1.5;
        double held = 0, whole = 0, land = 0;
        for (std::size_t t = 0; t < texels; t++)
            held += area[t] * std::max(0.0, sea - double(bare[t])), whole += area[t];
        rock::detail::flood(wet, m4, more, noise, n, 0.3, 0);
        rock::detail::settle_sea_lava(wet, bare, area, n, 6371, sea);
        const double now = rock::detail::level_holding(wet, area, held / whole);
        for (std::size_t t = 0; t < texels; t++)
            if (double(bare[t]) > sea)
                land = std::max(land, double(std::abs(wet[t] - bare[t])));
        std::fprintf(stderr, "mare: a sea at %.2f km stands at %.2f over its lava; its land moved %.3f km\n", sea, now, land);
        CHECK_NEAR(now, sea, 0.01);
        CHECK(land < 0.05);
    }

    // lone_craters_stay_dry: lava rose where a great basin had thinned the crust
    // (Wieczorek et al. 2013); a deep crater on thick crust, as most of the Moon's
    // far side, holds none however deep its floor, while one in the basin's reach fills.
    std::vector<float> g(texels), m2(texels * 4), out;
    const double lon = 2.2;
    const Vec3 lone{std::sin(lon), 0, std::cos(lon)}, near{std::sin(0.45), 0, std::cos(0.45)};
    each_texel(n, [&](std::size_t t, const Vec3 &d, double) {
        const double r = std::acos(std::clamp(d.z, -1.0, 1.0));
        g[t] = float(r < 0.7 ? -3 * (1 - std::pow(r / 0.7, 2)) : 0);
        for (const Vec3 &c : {lone, near})
            if (std::acos(std::clamp(dot(d, c), -1.0, 1.0)) < 0.07)
                g[t] = -4.5f;
    });
    rock::detail::flood(g, m2, more, noise, n, 0.045, 0, &out);
    double dry = 0, dry_n = 0, full = 0, full_n = 0;
    each_texel(n, [&](std::size_t t, const Vec3 &d, double) {
        if (dot(d, lone) > std::cos(0.05))
            dry += out[t], dry_n++;
        if (dot(d, near) > std::cos(0.05))
            full += out[t], full_n++;
    });
    std::fprintf(stderr, "mare: a lone deep crater's floor %.2f lava, one inside the basin %.2f\n", dry / dry_n, full / full_n);
    CHECK(dry / dry_n < 0.02 && full / full_n > 0.9);

    // covers_what_it_is_asked: `volcanism` is a share of the world. Over ground
    // full of craters lava once stopped in their bowls, round ponds over half of
    // it; there it must drown their rims (Mercury's plains: 0.27 in broad sheets).
    unsigned state = 11;
    auto uniform = [&] { return ((state = state * 1103515245u + 12345u) >> 8 & 0xffff) / 65536.0; };
    std::vector<Vec3> at;
    std::vector<double> wide;
    for (int k = 0; k < 400; k++) {
        const double z = 2 * uniform() - 1, a = 2 * M_PI * uniform(), r = std::sqrt(1 - z * z);
        at.push_back({r * std::cos(a), r * std::sin(a), z}), wide.push_back(0.04 + 0.12 * std::pow(uniform(), 3));
    }
    std::vector<float> rough(texels);
    each_texel(n, [&](std::size_t t, const Vec3 &d, double) {
        double z = 1.5 * std::sin(2 * d.x + 1) * std::cos(3 * d.y);   // broad swells
        for (std::size_t k = 0; k < at.size(); k++) {
            const double x = std::acos(std::clamp(dot(d, at[k]), -1.0, 1.0)) / wide[k];
            z += x < 1 ? 3 * x * x - 2.5 : x < 1.6 ? 0.5 * (1.6 - x) / 0.6 : 0;
        }
        rough[t] = float(z);
    });
    for (double asked : {0.12, 0.27, 0.5}) {
        std::vector<float> ground = rough, m3(texels * 4), over;
        rock::detail::flood(ground, m3, more, noise, n, asked, 0, &over);
        double covered = 0;
        for (float x : over)
            covered += x / double(texels);
        std::fprintf(stderr, "mare: asked for lava over %.2f of a cratered world, it lies over %.3f\n", asked, covered);
        CHECK(std::abs(covered - asked) < 0.1 * asked);
    }
}

// salt_before_later_craters: the bed is laid when the sea dried, so what
// landed since shows no salt; and most of an old one is under dust by now.
void salt(Device &device, const std::string &worlds)
{
    World w = load_world(worlds + "/twins/mars_twin.toml");
    rock::RockyDescription d = rocky_description(w);
    d.values["dust"] = 0;   // draws small craters too
    rock::RockyStats old_, young;
    History held;
    rock::bake_rocky(device, d, 256, &old_, false, &held);
    d.values["dried_gyr"] = 0.2;   // the same ground, its sea dried lately
    rock::bake_rocky(device, d, 256, &young, false, &held);
    std::fprintf(stderr, "salt: dried 0.2 Gyr ago, on %.4f of the world; as derived, %.4f; in %d later craters, %d salted\n",
                 young.salt_share, old_.salt_share, old_.later_craters, old_.later_salted);
    CHECK(old_.later_craters > 5);
    CHECK(old_.later_salted == 0);
    CHECK(young.salt_share > 0.005);
    CHECK(old_.salt_share < 5e-4);   // Mars's: ~640 deposits of ~24 km2 (Osterloo et al. 2010), 1e-4 of it
}

// flows_run_down: lava leaves a volcano downhill, keeps off the ground above
// its source, and is spent; a hot young world shows many flows, Mars few.
void lava(Device &device, const std::string &worlds)
{
    const int n = 96;
    const double R = 5000;
    std::vector<float> h(std::size_t(6) * n * n), flat(h.size(), 0.0f);
    const Vec3 top{0, 0, 1};
    each_texel(n, [&](std::size_t t, const Vec3 &d, double) {
        h[t] = float(8 * std::max(0.0, 1 - std::acos(std::clamp(dot(d, top), -1.0, 1.0)) / 0.3) + 8 * d.y);   // a cone on a plain that falls south
    });
    rock::Vent v;
    v.c = top, v.radius_rad = 0.2, v.peak_km = 8;
    unsigned state = 7;
    rock::StampRandom rng;
    rng.uniform = [&] { return ((state = state * 1103515245u + 12345u) >> 8 & 0xffff) / 65536.0; };
    rng.normal = [&] { double s = -6; for (int k = 0; k < 12; k++) s += rng.uniform(); return s; };
    const std::vector<float> age = rock::lava_flows(h, flat, n, R, {v}, 12, 300, 2e5, rng);
    double covered = 0, sphere = 0, north = 0, south = 0, oldest = 0;
    each_texel(n, [&](std::size_t t, const Vec3 &d, double w) {
        sphere += w;
        if (age[t] < rock::NO_FLOW)
            covered += w, oldest = std::max(oldest, double(age[t])), (d.y > 0 ? north : south) += w;
    });
    std::fprintf(stderr, "lava: 12 flows on %.3f of the world, north %.4f, south %.4f, oldest seen %.0f Myr\n", covered / sphere,
                 north / sphere, south / sphere, oldest);
    CHECK(covered / sphere > 0.001 && covered / sphere < 0.1);
    CHECK(oldest <= 300);
    CHECK(south > north);
    // flows_gather: the busier vent sends out more of them, and fissures open
    // near volcanoes and in the lows, but anywhere through a thin lid.
    rock::Vent busy = v, idle = v;
    busy.c = {1, 0, 0}, busy.activity = 9, idle.c = {-1, 0, 0};
    const std::vector<float> two = rock::lava_flows(flat, flat, n, R, {idle, busy}, 60, 300, 2e4, rng);
    double by_busy = 0, by_idle = 0;
    each_texel(n, [&](std::size_t t, const Vec3 &d, double w) {
        if (two[t] < rock::NO_FLOW)
            (d.x > 0 ? by_busy : by_idle) += w;
    });
    CHECK(by_busy > 3 * by_idle && by_idle > 0);
    auto nearby = [&](double anywhere) {
        int near = 0;
        for (const rock::Vent &f : rock::fissure_vents(flat, n, {v}, 400, anywhere, rng))
            near += dot(f.c, top) > std::cos(0.4);
        return near / 400.0;
    };
    const double thick = nearby(0), thin = nearby(1);
    std::fprintf(stderr, "lava: fissures within 0.4 of a volcano, %.2f through a thick lid, %.2f through a thin one\n", thick, thin);
    CHECK(thick > 0.3 && thin < 0.1);   // by chance, 0.04
    // flows_reach_out: an eruption leaves its vent in long fingers, not a round
    // puddle beside it (Tharsis's and Mauna Loa's flows: many times longer than wide).
    {
        const int m = 256;
        const double r_km = 3390;
        std::vector<float> plain(std::size_t(6) * m * m, 0.0f);
        rock::Vent u;
        u.c = top, u.radius_rad = 0.03;
        double reach = 0, edge = 0, from = 0;
        for (int k = 0; k < 12; k++) {
            const std::vector<float> one = rock::lava_flows(plain, plain, m, r_km, {u}, 1, 300, 6e4, rng);
            double area = 0, far = 0, near = 9, rim = 0;
            each_texel(m, [&](std::size_t t, const Vec3 &d, double) {
                if (one[t] >= rock::NO_FLOW)
                    return;
                const FacePoint q = cube_face_point(d);
                const int i = int((q.a * 0.5 + 0.5) * m), j = int((q.b * 0.5 + 0.5) * m);
                const double away = std::acos(std::clamp(dot(d, top), -1.0, 1.0));
                area += cube_texel_solid_angle(i, j, m), far = std::max(far, away), near = std::min(near, away);
                bool inside = true;
                for (int s = 0; s < 4; s++) {
                    const int x = i + (s == 0) - (s == 1), y = j + (s == 2) - (s == 3);
                    inside = inside && x >= 0 && y >= 0 && x < m && y < m && one[(std::size_t(q.face) * m + std::size_t(y)) * m + std::size_t(x)] < rock::NO_FLOW;
                }
                rim += inside ? 0 : cube_texel_solid_angle(i, j, m);
            });
            reach += far / std::sqrt(area / std::acos(-1.0)) / 12, edge += rim / area / 12, from = std::max(from, near);
        }
        std::fprintf(stderr, "lava: a flow reaches %.2f times its own even disc's radius, %.2f of it lies at an edge, and it starts within %.3f of its vent\n",
                     reach, edge, from);
        CHECK(reach > 2);
        CHECK(from < 0.03);
    }
    // edges_smooth: read off its coarse grid, a flow's straight edge is no staircase.
    std::vector<float> coarse(std::size_t(6) * 32 * 32, 5.0f);
    each_texel(32, [&](std::size_t t, const Vec3 &d, double) {
        const FacePoint p = cube_face_point(d);
        coarse[t] = p.a + 0.4 * p.b < 0.013 ? 5.0f : 90.0f;
    });
    double wrong = 0;
    for (int k = 0; k < 20000; k++) {
        const FacePoint p{4, rng.uniform() * 1.8 - 0.9, rng.uniform() * 1.8 - 0.9};
        wrong += (rock::flow_at(coarse, 32, cube_direction(p)) == 5.0f) != (p.a + 0.4 * p.b < 0.013);
    }
    const double stray = wrong / 20000 * 1.8 * 32 / 2 * 0.93;   // the mean distance astray, cells
    std::fprintf(stderr, "lava: a straight edge strays %.3f cells on average\n", stray);
    CHECK(stray < 0.2);   // the nearest cell: 0.24
    // margins_differ: some flows end in a crisp edge, others thin out over a score of km.
    double narrow = 1e9, wide = 0;
    for (int k = 0; k < 12; k++) {
        std::vector<float> one(std::size_t(6) * 128 * 128, rock::NO_FLOW);
        each_texel(128, [&](std::size_t t, const Vec3 &d, double) { one[t] = d.x < 0 ? float(3 + 7.37 * k) : rock::NO_FLOW; });
        double across = 0;
        for (int s = -200; s < 200; s++) {
            const double x = s * 0.5 / 3000;   // half a km a step, on a world 3,000 km in radius
            const double part = rock::flow_part(one, 128, cube_direction(cube_face_point({x, 0.1, 1})), 3000, 2).covered;
            across += part > 0.1 && part < 0.9 ? 0.5 : 0;
        }
        narrow = std::min(narrow, across), wide = std::max(wide, across);
    }
    std::fprintf(stderr, "lava: margins from %.0f to %.0f km wide\n", narrow, wide);
    CHECK(narrow < 10 && wide > 12 && wide < 50);
    World w = load_world(worlds + "/twins/mars_twin.toml");
    rock::RockyStats old_, hot;
    rock::bake_rocky(device, rocky_description(w), 128, &old_);
    w.numbers["body.age_gyr"] = 0.15, w.numbers["star.insolation"] = 3;
    rock::bake_rocky(device, rocky_description(w), 128, &hot);
    std::fprintf(stderr, "lava: flows of the last 300 Myr on %.3f of Mars, %.3f of it at 150 Myr old\n", old_.flow_share, hot.flow_share);
    CHECK(old_.flow_share < 0.1);   // Amazonian flows a few percent
    CHECK(hot.flow_share > 0.5);
    // few_craters_are_bright: on a young airless world too, for its ground is no older than they are.
    {
        const World y = parse_world("look = 1\nseed = 18\n[star]\ninsolation = 1.21\n[body]\nradius_km = 4570\ngravity = 7.25\nage_gyr = 0.79\nrotation_hours = 1283\n[composition]\natmosphere_bar = 0\n", "y");
        rock::RockyStats s;
        rock::bake_rocky(device, rocky_description(y), 256, &s);
        std::fprintf(stderr, "lava: %d of a young world's %d craters are bright\n", s.bright, s.craters);
        CHECK(s.bright > 0 && s.bright < 0.25 * s.craters);   // the youngest fifth; once all of them
        CHECK(s.flow_fresh > 0.05 && s.flow_fresh < 0.95);
    }
    // dust_covers_flows: the same flows lie dark for longer where no dust falls on them.
    auto fresh_under = [&](double dust) {
        w.numbers["rock.dust"] = dust;
        rock::RockyStats s;
        rock::bake_rocky(device, rocky_description(w), 128, &s);
        return s.flow_fresh;
    };
    const double clean = fresh_under(0), dusty = fresh_under(1);
    std::fprintf(stderr, "lava: mean freshness %.3f without dust, %.3f under it\n", clean, dusty);
    CHECK(dusty < 0.5 * clean && dusty > 0);
}

// paterae_differ: Io's calderas are not one kind: few floors are black, most
// olive or yellow, and fallout lies about some (Galileo's colour mosaic).
void paterae()
{
    int black = 0, middling = 0, pale = 0;
    double floors = 0, smudged = 0, red = 0, white = 0, sphere = 0;
    for (unsigned seed : {7u, 8u, 9u, 10u}) {   // a few great plumes swing one world's shares
        rock::Fields f;
        f.n = 256;
        const std::size_t T = std::size_t(6) * 256 * 256;
        f.height.assign(T, 0.0f), f.marks.assign(T * 4, 0.0f), f.more.assign(T * 4, 0.0f);
        unsigned state = seed * 7919;
        rock::StampRandom rng;
        rng.uniform = [&] { return ((state = state * 1103515245u + 12345u) >> 8 & 0xffff) / 65536.0; };
        rng.normal = [&] { double s = -6; for (int k = 0; k < 12; k++) s += rng.uniform(); return s; };
        const std::vector<rock::Vent> v = rock::calderas(f, 425, rng);
        for (const rock::Vent &p : v) {
            const FacePoint q = cube_face_point(p.c);
            const std::size_t t = (std::size_t(q.face) * 256 + std::size_t(std::min(255.0, (q.b * 0.5 + 0.5) * 256))) * 256 + std::size_t(std::min(255.0, (q.a * 0.5 + 0.5) * 256));
            const float pit = f.marks[t * 4 + 3];
            (pit > 0.8f ? black : pit > 0.45f ? middling : pale)++;
        }
        each_texel(256, [&](std::size_t t, const Vec3 &, double w) {
            sphere += w, floors += f.marks[t * 4 + 3] > 0.15f ? w : 0, smudged += f.marks[t * 4 + 2] > 0.2f ? w : 0;
            red += f.more[t * 4] > 0.3f ? w : 0, white += f.more[t * 4] < -0.3f ? w : 0;
        });
    }
    black /= 4, middling /= 4, pale /= 4;
    std::fprintf(stderr, "paterae: %d black, %d middling, %d pale; floors over %.3f, dark fallout %.3f, red %.3f, white %.3f\n", black, middling, pale,
                 floors / sphere, smudged / sphere, red / sphere, white / sphere);
    CHECK(black > 25 && middling > 120 && pale > 90);
    CHECK(floors / sphere > 0.012 && floors / sphere < 0.035);   // Io's: 0.025 (Williams et al. 2011)
    CHECK(smudged / sphere > 0.003 && smudged / sphere < 0.012);   // Io's: 0.006, and the next two 0.086 and 0.069 (Williams et al. 2011)
    CHECK(red / sphere > 0.05 && red / sphere < 0.12 && white / sphere > 0.04 && white / sphere < 0.1);
}

double correlation(const std::vector<double> &x, const std::vector<double> &y)
{
    double mx = 0, my = 0, xx = 0, yy = 0, xy = 0;
    const double n = double(x.size());
    for (std::size_t k = 0; k < x.size(); k++)
        mx += x[k] / n, my += y[k] / n;
    for (std::size_t k = 0; k < x.size(); k++)
        xx += (x[k] - mx) * (x[k] - mx), yy += (y[k] - my) * (y[k] - my), xy += (x[k] - mx) * (y[k] - my);
    return xy / std::sqrt(xx * yy);
}

// weather_carries: over a world all sea, each seed has its own weather and the
// same one twice; its cloud lies where the wind blows poleward, into air too
// cold for its vapour, and not where it comes back dry; tropical cyclones are
// cloudy; a faster spinner's westerlies lie nearer the equator.
void weather(Device &device)
{
    constexpr int n = 64;
    const std::size_t cells = std::size_t(6) * n * n;
    Buffer height(device, cells * 4), flood(device, cells * 16), climate(device, cells * 16);
    height.upload(std::vector<float>(cells, -4.0f));
    flood.upload(std::vector<float>(cells * 4, 1.0f));
    std::vector<float> calm(cells * 4, 0.0f);
    for (std::size_t t = 0; t < cells; t++)
        calm[t * 4 + 1] = 1;
    climate.upload(calm);
    std::vector<float> rows;
    for (int b = 0; b < rock::CLIMATE_BANDS; b++) {
        const double lat = rock::band_lat_deg(b) * M_PI / 180, s = std::sin(lat);
        const float k = float(300 - 45 * s * s), rain = float(0.6 + 1.6 * std::exp(-std::pow(lat / 0.15, 2)));
        for (int r = 0; r < rock::CLIMATE_STEPS + 2; r++)
            rows.insert(rows.end(), {k, r < rock::CLIMATE_STEPS ? k : 0.0f, rain, 1.0f});
    }
    each_texel(rock::CLIMATE_MAP_N, [&](std::size_t, const Vec3 &d, double) {   // the same on the map
        const float k = float(300 - 45 * d.y * d.y);
        rows.insert(rows.end(), {k, k, k, 0.0f});
    });
    rows.resize(rows.size() + std::size_t(6) * rock::CLIMATE_MAP_N * rock::CLIMATE_MAP_N * 4, 0.0f);   // and its sea ice
    Buffer table(device, rows.size() * 4);
    table.upload(rows);
    rock::WeatherInput in;
    in.n = n, in.height = &height, in.flood = &flood, in.climate = &climate, in.table = &table;
    const double el = std::sqrt(0.3 * 0.3 + 0.27 * 0.27 + 0.9 * 0.9);
    const Vec3 eye{0.3 / el, 0.27 / el, 0.9 / el};
    in.cyclones = {{eye, 0.08}};
    const rock::Weather one = rock::run_weather(device, in), again = rock::run_weather(device, in);
    in.seed = 2;
    const rock::Weather other = rock::run_weather(device, in);
    CHECK(one.cloud == again.cloud);
    std::vector<double> a, b, carried, cloud;
    double storm = 0, storms = 0;
    each_texel(one.n, [&](std::size_t t, const Vec3 &d, double w) {
        if (dot(d, eye) > std::cos(0.03))
            storm += w * one.cloud[t * 2], storms += w;
        const double lat = lat_deg(d);
        if (std::abs(lat) < 35 || std::abs(lat) > 65)
            return;
        a.push_back(one.cloud[t * 2]), b.push_back(other.cloud[t * 2]);
        const FacePoint p = cube_face_point(d);
        const int m = one.wind_n, i = std::clamp(int((p.a * 0.5 + 0.5) * m), 0, m - 1), j = std::clamp(int((p.b * 0.5 + 0.5) * m), 0, m - 1);
        const std::size_t q = ((std::size_t(p.face) * std::size_t(m) + std::size_t(j)) * std::size_t(m) + std::size_t(i)) * 4;
        carried.push_back((lat > 0 ? 1 : -1) * one.whole_wind[q + 1] / std::cos(lat * M_PI / 180));   // north, where it is horizontal
        cloud.push_back(one.cloud[t * 2]);
    });
    const double alike = correlation(a, b), poleward = correlation(carried, cloud);
    std::fprintf(stderr, "weather: wind %.1f m/s, eddies %.1f; two seeds alike %.2f; cloud with poleward wind %.2f; a cyclone %.1f sd\n",
                 one.wind_ms, one.eddy_ms, alike, poleward, storm / storms);
    // storms_keep_their_curl: a storm's arms stand out against its own clear air
    // wherever it is, not only in the few the whole world's spread is set by.
    std::vector<float> c0(one.cloud.size() / 2), c2(c0.size());
    for (std::size_t t = 0; t < c0.size(); t++)
        c0[t] = one.cloud[t * 2], c2[t] = c0[t] * c0[t];
    const std::vector<float> mid = box_faces(c0, one.n, 23), sq = box_faces(c2, one.n, 23);   // ~900 km
    std::vector<double> local;
    each_texel(one.n, [&](std::size_t t, const Vec3 &d, double) {
        if (std::abs(lat_deg(d)) > 35 && std::abs(lat_deg(d)) < 65)
            local.push_back(std::sqrt(std::max(0.0, double(sq[t]) - double(mid[t]) * mid[t])));
    });
    std::sort(local.begin(), local.end());
    std::fprintf(stderr, "weather: cloud's spread within 900 km in the storm belts: %.2f sd in the middling place, %.2f in the calmest tenth\n",
                 local[local.size() / 2], local[local.size() / 10]);
    // ice_trails_from_storms: high cloud is what the wind has carried off deep cloud's
    // tops: over more of the tropics than the showers are, but none far from all of them.
    // (It was noise drawn out along the latitudes, wherever the air was damp.)
    std::vector<float> showers(c0.size());
    for (std::size_t t = 0; t < c0.size(); t++)
        showers[t] = one.towers[t * 2] > 0.1f;
    const std::vector<float> near = box_faces(showers, one.n, 41);   // ~1600 km
    double wet = 0, icy = 0, area = 0, by[2] = {}, by_area[2] = {};
    each_texel(one.n, [&](std::size_t t, const Vec3 &d, double w) {
        const double ice = one.towers[t * 2 + 1];
        CHECK(ice >= 0 && ice <= 1);
        if (std::abs(lat_deg(d)) > 20)
            return;
        area += w, wet += w * showers[t], icy += w * (ice > 0.1);
        const int far = near[t] < 1e-4f;
        by[far] += w * ice, by_area[far] += w;
    });
    std::fprintf(stderr, "weather: in the tropics showers over %.2f, ice cloud over %.2f; its mean %.3f near showers, %.3f far from any\n",
                 wet / area, icy / area, by[0] / by_area[0], by_area[1] > 0 ? by[1] / by_area[1] : 0.0);
    CHECK(icy > 1.2 * wet);
    CHECK(by_area[1] == 0 || by[1] / by_area[1] < 0.3 * by[0] / by_area[0]);
    CHECK(local[local.size() / 2] > 0.25);   // 0.15 when one spread, the whole world's, set the scale
    CHECK(one.eddy_ms > 6 && one.eddy_ms < 20);   // Earth's transient eddies ~10 to 15 m/s aloft
    CHECK(std::abs(alike) < 0.3);
    CHECK(poleward > 0.2);
    CHECK(storm / storms > 1);
    CHECK(rock::steering_wind(5, 30, 1) < 0 && rock::steering_wind(45, 30, 1) > 10);
    CHECK(rock::steering_wind(25, 15, 1) > 10 && rock::steering_wind(25, 30, 1) < 6);
}

// clouds_have_depth: a cloud's brightness goes by how much water it holds, so
// most cloud is part-clear and only the thick cores are white.
void clouds(Device &device, const std::string &worlds)
{
    const World w = load_world(worlds + "/twins/earth_twin.toml");
    const int n = 128;
    const BakedWorld b = rock::bake_rocky(device, rocky_description(w), n);
    double sphere = 0, any = 0, middling = 0, white = 0, mean = 0;
    each_texel(n, [&](std::size_t t, const Vec3 &, double a) {
        const double c = b.clouds[t * 4 + 3];
        sphere += a, mean += a * c;
        if (c > 0.05)
            any += a, middling += a * (c > 0.1 && c < 0.6), white += a * (c > 0.75);
    });
    std::fprintf(stderr, "clouds: over %.2f of the world, mean cover %.2f; of the cloud, %.2f middling, %.2f white\n",
                 any / sphere, mean / sphere, middling / any, white / any);
    CHECK(any / sphere > 0.55 && any / sphere < 0.8);     // Earth's ~0.67 (ISCCP)
    CHECK(mean / sphere > 0.22 && mean / sphere < 0.42);  // the light they turn back
    CHECK(middling / any > 0.55);
    CHECK(white / any > 0.03 && white / any < 0.3);
    // tropics_lie_open: a warm sea is mostly clear, with bright clumps. From orbit (VIIRS, three
    // days over the Pacific within 17 degrees) it turns back 0.18 of red light, 0.06 in the middling
    // place, 0.58 in the brightest tenth.
    std::vector<double> open_sea;
    double area = 0, covered = 0;
    each_texel(n, [&](std::size_t t, const Vec3 &d, double a) {
        if (std::abs(lat_deg(d)) > 17 || b.height[t * 4] > b.sea_level_m + 1)
            return;
        open_sea.push_back(b.clouds[t * 4 + 3]);
        area += a, covered += a * b.clouds[t * 4 + 3];
    });
    std::sort(open_sea.begin(), open_sea.end());
    const double middle = open_sea[open_sea.size() / 2], tenth = open_sea[open_sea.size() * 9 / 10];
    std::fprintf(stderr, "clouds: tropical sea %.2f covered, the middling place %.2f, the brightest tenth %.2f\n", covered / area, middle, tenth);
    CHECK(covered / area > 0.1 && covered / area < 0.26);
    CHECK(middle < 0.15);
    CHECK(tenth > 0.35);
    // forests_are_cloudy: rain forest is about twice as cloudy as the tropical sea (VIIRS, the same
    // days: 0.37 over the Amazon, the Congo, Borneo and New Guinea, 0.19 over the seas).
    double woods = 0, over_woods = 0;
    each_texel(n, [&](std::size_t t, const Vec3 &d, double a) {
        if (std::abs(lat_deg(d)) < 12 && b.height[t * 4] > b.sea_level_m + 1 && b.detail2[t * 4] > 0.5f)
            woods += a, over_woods += a * b.clouds[t * 4 + 3];
    });
    std::fprintf(stderr, "clouds: rain forest over %.3f of the world, %.2f covered\n", woods / sphere, over_woods / woods);
    CHECK(woods / sphere > 0.003);
    CHECK(over_woods / woods > 1.3 * covered / area && over_woods / woods < 0.6);
    // Crisp: cloud water's variance falls as k^-5/3 from 100 km or more down
    // (Cahalan and Snider 1989), so its differences grow 1.59 times a doubling of
    // the distance between two places; a smoothed one's grow up to 4 times.
    double apart[2] = {0, 0};
    for (int f = 0; f < 6; f++)
        for (int j = 0; j < n; j++)
            for (int i = 0; i + 2 < n; i++)
                for (int k = 0; k < 2; k++) {
                    const std::size_t row = std::size_t(f * n * n + j * n + i) * 4 + 3;
                    const double by = b.clouds[row + std::size_t(k + 1) * 4] - b.clouds[row];
                    apart[k] += by * by;
                }
    std::fprintf(stderr, "clouds: differences grow %.2f times from one texel to two\n", apart[1] / apart[0]);
    CHECK(apart[1] / apart[0] > 1.3 && apart[1] / apart[0] < 1.9);
}

// low_cloud_follows_the_weather: another weather seed moves all a world's cloud, the low cloud
// under the highs too, and none of its ground. Places there, each against its latitude's
// mean, are hardly more alike than chance; what likeness is left is the coasts' and the cold currents'.
void weather_seed(Device &device, const std::string &worlds)
{
    const int n = 128, seeds = 2, rows = 30;   // two: a minute each, nearly all of it the same ground
    std::vector<BakedWorld> b;
    for (int k = 0; k < seeds; k++) {
        World w = load_world(worlds + "/twins/earth_twin.toml");
        w.numbers["seeds.weather"] = 101 + k;
        b.push_back(bake_world(device, w, n, BakeOptions{}));
        CHECK(b.back().height == b[0].height);
    }
    std::vector<std::vector<double>> off(seeds);   // each place's cloud against its latitude's
    for (int k = 0; k < seeds; k++) {
        std::vector<double> mean(rows), count(rows);
        for (int pass = 0; pass < 2; pass++)
            each_texel(n, [&](std::size_t t, const Vec3 &d, double) {
                const double lat = lat_deg(d);
                if (std::abs(lat) < 18 || std::abs(lat) >= 33 || b[0].height[t * 4] > b[0].sea_level_m + 1)
                    return;
                const int row = int(std::abs(lat) - 18) + (lat < 0 ? 15 : 0);
                if (pass == 0)
                    mean[std::size_t(row)] += b[std::size_t(k)].clouds[t * 4 + 3], count[std::size_t(row)]++;
                else
                    off[std::size_t(k)].push_back(b[std::size_t(k)].clouds[t * 4 + 3] - mean[std::size_t(row)] / count[std::size_t(row)]);
            });
    }
    double alike = 0;
    int pairs = 0;
    for (int i = 0; i < seeds; i++)
        for (int j = i + 1; j < seeds; j++, pairs++) {
            double ij = 0, ii = 0, jj = 0;
            for (std::size_t t = 0; t < off[std::size_t(i)].size(); t++) {
                const double x = off[std::size_t(i)][t], y = off[std::size_t(j)][t];
                ij += x * y, ii += x * x, jj += y * y;
            }
            alike += ij / std::sqrt(ii * jj);
        }
    alike /= pairs;
    std::fprintf(stderr, "weather seed: cloud over the highs' sea alike by %.2f from one seed to another\n", alike);
    CHECK(alike < 0.15);
}

// no_cloud_ends_on_a_parallel: nowhere does thick cloud over land give way to clear sky all along
// one latitude. (Cumulus over the rain forests did at the rain belt's edge, 27 south in this weather.)
void cloud_edges(Device &device, const std::string &worlds)
{
    const int n = 512, across = 4 * n, rows = 120 * n / 90;   // rows a texel apart, 60 south to 60 north
    World w = load_world(worlds + "/twins/earth_twin.toml");
    w.numbers["seeds.weather"] = 102;
    const BakedWorld b = bake_world(device, w, n, BakeOptions{});
    const auto texel = [&](int row, int i) {
        const double lat = (row * 90.0 / n - 60) * M_PI / 180, lon = (i + 0.5) * 2 * M_PI / across;
        const FacePoint p = cube_face_point(Vec3{std::cos(lat) * std::cos(lon), std::sin(lat), std::cos(lat) * std::sin(lon)});
        const int x = std::clamp(int((p.a * 0.5 + 0.5) * n), 0, n - 1), y = std::clamp(int((p.b * 0.5 + 0.5) * n), 0, n - 1);
        return (std::size_t(p.face) * std::size_t(n) + std::size_t(y)) * std::size_t(n) + std::size_t(x);
    };
    double most = 0, at = 0;
    for (int row = 0; row + 2 < rows; row++) {
        int ends = 0;   // going north, less those going south
        for (int i = 0; i < across; i++) {
            const std::size_t south = texel(row, i), north = texel(row + 2, i);
            if (std::min(b.height[south * 4], b.height[north * 4]) < b.sea_level_m + 1)
                continue;
            const float s = b.clouds[south * 4 + 3], t = b.clouds[north * 4 + 3];
            ends += s > 0.2f && t < 0.03f ? 1 : t > 0.2f && s < 0.03f ? -1 : 0;
        }
        if (std::abs(ends) > most * across)
            most = std::abs(ends) / double(across), at = (row + 1) * 90.0 / n - 60;
    }
    std::fprintf(stderr, "cloud edges: thick cloud over land ends together along %.4f of a parallel at most, at %.1f\n", most, at);
    CHECK(most < 0.025);   // (0.040 with that fault; the rain band itself lies along a parallel, and ends so here and there)
}

// locked_air_follows_gill: heat at noon lifts air there and blows it out aloft, the same every way on a
// world that hardly turns; the spin keeps it near the equator and its cloud east of noon (Gill 1980).
void noon_air()
{
    const int n = 48;
    double high_share[2], east_of_noon[2], uneven[2];
    for (int k = 0; k < 2; k++) {
        const rock::LockedAir air = rock::locked_air({6800, k ? 2400.0 : 24.0, 0.74, 0.9}, n);
        double mean = 0, all = 0, rise = 0, high = 0, east = 0, out = 0, round_ = 0;
        each_texel(n, [&](std::size_t t, const Vec3 &d, double a) {
            const float *v = &air.aloft[t * 4];
            CHECK(std::abs(v[0] * d.x + v[1] * d.y + v[2] * d.z) < 1e-3);   // level
            mean += a * v[3], all += a;
            if (v[3] > 0)
                rise += a * v[3], high += a * v[3] * (std::abs(lat_deg(d)) > 35), east += a * v[3] * (-d.z);
            if (d.x > 0.3 && d.x < 0.9) {   // the wind away from noon, and across that
                const double s = std::sqrt(1 - d.x * d.x);
                const double away = (-v[0] * (1 - d.x * d.x) + d.x * (v[1] * d.y + v[2] * d.z)) / s;
                out += a * away, round_ += a * std::abs(std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) - std::abs(away));
            }
        });
        CHECK(std::abs(mean / all) < 0.01);   // as much sinks as rises
        CHECK(out > 0);
        high_share[k] = high / rise, east_of_noon[k] = east / rise, uneven[k] = round_ / out;
        std::fprintf(stderr, "noon air: turning in %d days, %.1f m/s at most; %.2f of its rising past 35 degrees, %.2f east of noon; %.2f of its wind not straight out\n",
                     k ? 100 : 1, air.fastest_ms, high_share[k], east_of_noon[k], uneven[k]);
        CHECK(air.fastest_ms > 4 && air.fastest_ms < 40);
    }
    CHECK(high_share[0] < 0.6 * high_share[1]);
    CHECK(east_of_noon[0] > 0.02 && std::abs(east_of_noon[1]) < 0.02);
    CHECK(uneven[1] < 0.5 * uneven[0]);
}

// locked_clouds_by_spin: under its star a slow spinner has a thick shield of cloud, a fast one less, its
// cloud blown toward evening; cold night air has little to make cloud of (Yang et al. 2014, whose models
// turn back far more light the slower they turn); and the weather's seed moves it all.
void locked_clouds(Device &device, const std::string &worlds)
{
    World w = load_world(worlds + "/twins/earth_twin.toml");
    w.numbers["composition.water"] = 6;
    rock::RockyDescription d = rocky_description(w);
    d.values["tidally_locked"] = 1, d.values["insolation"] = 0.8, d.values["clouds"] = 0.55;
    d.values["erosion"] = 0, d.values["continents"] = 0;
    const int n = 64;
    double noon[3], night[3], day[3];
    std::vector<double> seeds[2];
    for (int k = 0; k < 4; k++) {   // 1, 6 and 40 days; then 40 again in another weather
        const double days[] = {1, 6, 40, 40};
        const double size[] = {1, 2.5, 2.5, 2.5};
        d.values["rotation_h"] = days[k] * 24, d.values["eddy"] = size[k];
        d.weather_seed = k == 3 ? 99 : 7;
        rock::RockyStats st;
        const BakedWorld b = rock::bake_rocky(device, d, n, &st);
        double c[3] = {}, a[3] = {};
        each_texel(n, [&](std::size_t t, const Vec3 &v, double area) {
            const double cover = b.clouds[t * 4 + 3];
            const bool in[3] = {v.x > 0.87, v.x < -0.5, v.x > 0.5};
            for (int z = 0; z < 3; z++)
                c[z] += area * cover * in[z], a[z] += area * in[z];
            if (k >= 2 && v.x > 0)
                seeds[k - 2].push_back(cover);
        });
        std::fprintf(stderr, "locked clouds: turning in %.0f days, %.2f covered near noon, %.2f by day, %.2f by night; eddies %.1f m/s\n", days[k], c[0] / a[0],
                     c[2] / a[2], c[1] / a[1], st.eddy_ms);
        CHECK(st.eddy_ms > 1 && st.eddy_ms < 22);
        if (k < 3)
            noon[k] = c[0] / a[0], night[k] = c[1] / a[1], day[k] = c[2] / a[2];
    }
    for (int k = 0; k < 3; k++)
        CHECK(day[k] > 1.5 * night[k]);
    CHECK(noon[2] > 1.3 * noon[0] && noon[2] > 0.5);
    const double alike = correlation(seeds[0], seeds[1]);
    std::fprintf(stderr, "locked clouds: two seeds' days alike %.2f\n", alike);
    CHECK(alike < 0.8);
}

// cloud_systems: cloud gathers into long bands, as Earth's does, not into tufts strewn evenly: the
// tropics' showers along the line where the trades meet, the storm belts' along fronts. How banded: the
// structure tensor of cloud blurred to 250 km, taken over 900 km, 0 for round lumps, 1 for straight bands.
// Three days of VIIRS over open sea give 0.40 in the tropics, whose cloudiest latitude has 2.0 times their
// mean, and 0.50 in the storm belts; before the fronts were drawn ours had 0.28, 1.5 and 0.39.
void cloud_systems(Device &device, const std::string &worlds)
{
    constexpr int H = 360, W = 720, n = 256;
    const double km = 20015.0 / H;
    double tropics = 0, peak = 0, storms = 0;
    for (int seed = 101; seed < 104; seed++) {
        World w = load_world(worlds + "/twins/earth_twin.toml");
        w.numbers["composition.water"] = 6, w.numbers["seeds.weather"] = seed;
        rock::RockyDescription d = rocky_description(w);
        d.values["erosion"] = 0, d.values["continents"] = 0;   // sea nearly everywhere, and no history to run
        const BakedWorld b = rock::bake_rocky(device, d, n);
        std::vector<double> cover(std::size_t(H) * W), sea(cover.size());
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                const double lat = M_PI / 2 - (y + 0.5) * M_PI / H, lon = (x + 0.5) * 2 * M_PI / W;
                const FacePoint p = cube_face_point(Vec3{std::cos(lat) * std::cos(lon), std::sin(lat), std::cos(lat) * std::sin(lon)});
                const int i = std::clamp(int((p.a * 0.5 + 0.5) * n), 0, n - 1), j = std::clamp(int((p.b * 0.5 + 0.5) * n), 0, n - 1);
                const std::size_t t = (std::size_t(p.face) * std::size_t(n) + std::size_t(j)) * std::size_t(n) + std::size_t(i);
                cover[std::size_t(y) * W + std::size_t(x)] = b.clouds[t * 4 + 3];
                sea[std::size_t(y) * W + std::size_t(x)] = b.detail2[t * 4 + 1] > 0.9 ? 1 : 0;
            }
        const auto banded = [&](int lat0, int lat1, double *row_peak) {
            const int top = (90 - lat1) * H / 180, rows = (lat1 - lat0) * H / 180;
            const double squeeze = std::cos((lat0 + lat1) * 0.5 * M_PI / 180);
            double sum = 0, count = 0, most = 0;
            for (int y = 0; y < rows; y++) {
                double s = 0, c = 1e-9;
                for (int x = 0; x < W; x++)
                    s += cover[std::size_t(top + y) * W + std::size_t(x)] * sea[std::size_t(top + y) * W + std::size_t(x)], c += sea[std::size_t(top + y) * W + std::size_t(x)];
                sum += s, count += c, most = std::max(most, s / c);
            }
            if (row_peak)
                *row_peak += most / (sum / count) / 3;
            const auto blur = [&](std::vector<double> v, double wide_km) {
                const double sy = wide_km / km / 2.355, sx = sy / squeeze;
                std::vector<double> o(v.size());
                const auto pass = [&](double s, bool along) {
                    const int reach = int(3 * s) + 1;
                    for (int y = 0; y < rows; y++)
                        for (int x = 0; x < W; x++) {
                            double a = 0, c = 0;
                            for (int k = -reach; k <= reach; k++) {
                                const double g = std::exp(-0.5 * k * k / (s * s));
                                a += g * (along ? v[std::size_t(y) * W + std::size_t((x + k + W) % W)] : v[std::size_t(std::clamp(y + k, 0, rows - 1)) * W + std::size_t(x)]), c += g;
                            }
                            o[std::size_t(y) * W + std::size_t(x)] = a / c;
                        }
                    v.swap(o);
                };
                pass(sx, true), pass(sy, false);
                return v;
            };
            std::vector<double> f(std::size_t(rows) * W);
            for (std::size_t t = 0; t < f.size(); t++)
                f[t] = (cover[std::size_t(top) * W + t] - sum / count) * sea[std::size_t(top) * W + t];
            f = blur(f, 250);
            std::vector<double> xx(f.size()), yy(f.size()), xy(f.size());
            for (int y = 0; y < rows; y++)
                for (int x = 0; x < W; x++) {
                    const auto at = [&](int j, int i) { return f[std::size_t(std::clamp(j, 0, rows - 1)) * W + std::size_t((i + W) % W)]; };
                    const double gx = (at(y, x + 1) - at(y, x - 1)) / 2 / squeeze, gy = (at(y + 1, x) - at(y - 1, x)) / 2;
                    const std::size_t t = std::size_t(y) * W + std::size_t(x);
                    xx[t] = gx * gx, yy[t] = gy * gy, xy[t] = gx * gy;
                }
            xx = blur(xx, 900), yy = blur(yy, 900), xy = blur(xy, 900);
            double one_way = 0, all = 0;
            for (std::size_t t = 0; t < f.size(); t++)
                one_way += std::hypot(xx[t] - yy[t], 2 * xy[t]), all += xx[t] + yy[t];
            return one_way / all;
        };
        tropics += banded(-15, 15, &peak) / 3;
        storms += (banded(36, 58, nullptr) + banded(-58, -36, nullptr)) / 6;
    }
    std::fprintf(stderr, "cloud systems: the tropics' cloud %.2f banded, its cloudiest latitude %.2f times their mean; the storm belts' %.2f banded\n", tropics, peak, storms);
    CHECK(tropics > 0.34 && tropics < 0.55);
    CHECK(peak > 1.6 && peak < 2.6);
    CHECK(storms > 0.40);
}

// ice_ages_leave_lakes: hollows their glaciers dug hold water, mostly in the
// cold, and too little of the world for any but the largest to show at this size.
World cool_world(double sun, double tilt, double water, uint32_t seed, double radius_km, double hours)
{
    World w;
    w.look = 1, w.seed = seed, w.name = "cool";
    w.numbers = {{"star.insolation", sun}, {"body.radius_km", radius_km}, {"body.rotation_hours", hours}, {"body.obliquity_deg", tilt},
                 {"composition.water", water}, {"composition.atmosphere_bar", 1}};
    return w;
}

// one_climate: the climate a cool world is drawn with is that of the sea it is
// drawn with. Counting all its water as ice once gave it a dry world's, 289 K
// under a sea that would freeze; sheets that froze it once left its map thawed.
void one_climate(const char *name, const rock::RockyStats &st, double least_k, double most_k)
{
    std::fprintf(stderr, "cool seas: %s, %.1f K on the map, %.1f K by latitude, %.3f km of water in land ice\n", name, st.climate_mean_k, st.climate_bands_k, st.land_ice_km);
    CHECK(st.climate_mean_k > least_k && st.climate_mean_k < most_k);
    // (A world on the brink of freezing, as the deeper one is, runs some 7 K colder
    // on the map than by latitude; those two faults were 30 K and more.)
    CHECK_NEAR(st.climate_bands_k, st.climate_mean_k, 8);
}

void ice_lakes(Device &device, const std::string &worlds)
{
    rock::RockyStats st;
    rock::bake_rocky(device, rocky_description(load_world(worlds + "/twins/earth_twin.toml")), 128, &st);
    std::fprintf(stderr, "ice: its lakes over %.5f of the world, %.0f%% of them past 40 degrees\n", st.ice_lake_share, 100 * st.ice_lake_cold);
    CHECK(st.ice_lake_share > 0 && st.ice_lake_share < 0.02);
    CHECK(st.ice_lake_cold > 0.5);

    // no_mountains_of_drift: a cool world whose ice ages lock up all its thin
    // sea. Its drift once piled into one peak 120 km high.
    rock::RockyStats cs;
    const BakedWorld cool = rock::bake_rocky(device, rocky_description(cool_world(0.93, 22, 0.55, 57, 6100, 21)), 64, &cs);
    one_climate("nearly frozen, thin sea", cs, 200, 262);   // its sea freezes over at its fullest
    CHECK(cs.land_ice_km > 0.1 && cs.land_ice_km < 0.5);     // its sheets draw the sea down, and leave some
    double top = -1e9;
    for (std::size_t t = 0; t < cool.height.size(); t += 4)
        top = std::max(top, double(cool.height[t]));
    std::fprintf(stderr, "ice: a cool world's highest ground %.1f km\n", top / 1000);
    CHECK(top < 15000);
}

// cool_seas: sheets as large as the climate they make can feed, on worlds they would freeze over.
void cool_seas(Device &device, bool thin)
{
    const double water = thin ? 0.45 : 1.5;
    rock::RockyStats st;
    rock::bake_rocky(device, rocky_description(thin ? cool_world(0.97, 22, water, 412, 5800, 21) : cool_world(0.93, 22, water, 57, 6100, 21)), 64, &st);
    one_climate(thin ? "thin" : "deeper", st, 258, 281);
    CHECK(st.land_ice_km > 0.1 && st.land_ice_km < 0.8 * water);
}

// cold_hazy: a world like Titan (another seed: its terrain is not the point)
// has lakes by its poles, where its slow turning lets the summer rain fall and
// its rain has eaten hollows, and dunes of its haze's sand about its equator.
void cold_hazy(Device &device, const std::string &worlds)
{
    World w = load_world(worlds + "/veiled/titan.toml");
    w.seed = 3;
    rock::RockyStats st;
    rock::bake_rocky(device, rocky_description(w), 128, &st);
    std::fprintf(stderr, "cold and hazy: lakes over %.4f of it, %.0f%% of them past 50 degrees; dunes over %.3f, %.0f%% within 30 and %.0f%% past 60\n", st.pool_share,
                 100 * st.pool_polar, st.sand_share, 100 * st.sand_tropic, 100 * st.sand_polar);
    CHECK(st.pool_share > 0.004 && st.pool_share < 0.05 && st.pool_polar > 0.5);   // 0.23 of it is past 50 degrees
    CHECK(st.sand_share > 0.05 && st.sand_share < 0.3 && st.sand_tropic > 0.55 && st.sand_polar < 0.13);   // 0.5 of it is within 30
    // Titan's own seed has a pit 5 km deep: the climate's heights once counted from its floor, and froze the plains.
    w.seed = 1;
    rock::bake_rocky(device, rocky_description(w), 64, &st);
    std::fprintf(stderr, "cold and hazy: with a deep pit, glaciers over %.3f of the land\n", st.glacier_share);
    CHECK(st.glacier_share < 0.05);
}

// sand_on_the_wind: a dry world's sand lies in seas and shows in its maps;
// a wet world's plants hold it, and with no wind none moves.
void sand(Device &device, const std::string &worlds, bool none)
{
    rock::History held;   // one terrain for both deserts
    auto bake = [&](const char *name, bool still, rock::RockyStats &st) {
        rock::RockyDescription d = rocky_description(load_world(worlds + name));
        d.values["clouds"] = 0, d.values["dust_storms"] = 0;
        if (still)
            d.values["wind_ms"] = 0;
        return rock::bake_rocky(device, d, 64, &st, false, none ? nullptr : &held);
    };
    rock::RockyStats desert, calm, jungle, moon;
    if (none) {
        bake("/catalogue/jungle.toml", false, jungle), bake("/twins/moon_twin.toml", false, moon);
        std::fprintf(stderr, "sand: %.4f of the jungle under it, %.4f of the moon\n", jungle.sand_share, moon.sand_share);
        CHECK(jungle.sand_share < 0.02 && moon.sand_share == 0);
        return;
    }
    const BakedWorld a = bake("/catalogue/desert.toml", false, desert), b = bake("/catalogue/desert.toml", true, calm);
    double changed = 0;
    for (std::size_t t = 0; t < a.albedo.size() / 4; t++)
        changed += std::abs(double(a.albedo[t * 4]) - double(b.albedo[t * 4])) > 0.02 ? 4.0 / double(a.albedo.size()) : 0;
    std::fprintf(stderr, "sand: %.3f of the desert under it (%.3f of its open ground, %.1f m), drawn over %.3f\n", desert.sand_share,
                 desert.sand_dry_share, desert.sand_m, changed);
    CHECK(desert.sand_share > 0.02 && desert.sand_share < 0.6);
    CHECK(changed > 0.02);
    CHECK(calm.sand_share == 0);
}

// dust_follows_ground: a dusty world's bright and dark are its terrain's:
// thin air on high ground can't lift the dust again, dark sand gathers in
// hollows, and dust lies long in the lee of what stands up.
void dust(Device &device, const std::string &worlds)
{
    World w = load_world(worlds + "/twins/mars_twin.toml");
    rock::RockyDescription d = rocky_description(w);
    d.values["salt"] = 0, d.values["caps"] = 0, d.values["clouds"] = 0, d.values["dust_storms"] = 0;
    // Over four worlds: one world's great winds would hide or feign it.
    const int n = 128, worlds_n = 4;
    double with_height = 0, with_hollow = 0;
    for (int k = 0; k < worlds_n; k++) {
        d.seed = 11 + k;
        const BakedWorld b = rock::bake_rocky(device, d, n);
        auto height_at = [&](const Vec3 &v) {
            const FacePoint p = cube_face_point(v);
            const int i = std::clamp(int((p.a * 0.5 + 0.5) * n), 0, n - 1), j = std::clamp(int((p.b * 0.5 + 0.5) * n), 0, n - 1);
            return double(b.height[(std::size_t(p.face * n + j) * n + std::size_t(i)) * 4]) / 1000;
        };
        std::vector<double> tone, high, hollow;
        each_texel(n, [&](std::size_t t, const Vec3 &v, double) {
            if (t % 11 || std::abs(lat_deg(v)) > 70)
                return;
            // The mean height round it, at ~100 km and ~600 km.
            double near = 0, far = 0;
            const double cl = std::sqrt(1 - v.y * v.y);
            const Vec3 e{v.z / cl, 0, -v.x / cl}, u{v.y * e.z - v.z * e.y, v.z * e.x - v.x * e.z, v.x * e.y - v.y * e.x};
            for (int k = 0; k < 16; k++) {
                const double a = k * M_PI / 8, c = std::cos(a), s = std::sin(a);
                auto at = [&](double r) {
                    Vec3 q{v.x + r * (c * e.x + s * u.x), v.y + r * (c * e.y + s * u.y), v.z + r * (c * e.z + s * u.z)};
                    const double l = std::sqrt(dot(q, q));
                    return height_at({q.x / l, q.y / l, q.z / l});
                };
                near += at(100.0 / 3390) / 16, far += at(600.0 / 3390) / 16;
            }
            tone.push_back(b.albedo[t * 4] * 0.2126 + b.albedo[t * 4 + 1] * 0.7152 + b.albedo[t * 4 + 2] * 0.0722);
            high.push_back(far);
            hollow.push_back(near - b.height[t * 4] / 1000);
        });
        const double r = correlation(tone, high), q = correlation(tone, hollow);
        std::fprintf(stderr, "dust: world %d, brightness against broad height %.2f, against hollows %.2f\n", k, r, q);
        with_height += r / worlds_n, with_hollow += q / worlds_n;
    }
    std::fprintf(stderr, "dust: mean, against broad height %.2f, against hollows %.2f\n", with_height, with_hollow);
    CHECK(with_height > 0.2);
    CHECK(with_height < 0.9);   // the winds' own regions too, not a height map
    CHECK(with_hollow < -0.1);
    // storms_are_the_dust: a storm is as red as the ground it was raised from.
    auto storm_red = [&](double rust) {
        d.values["dust_storms"] = 3, d.values["rust"] = rust;
        const BakedWorld s = rock::bake_rocky(device, d, 64);
        double red = 0, blue = 0;
        for (std::size_t t = 0; t < s.clouds.size() / 4; t++)
            if (s.clouds[t * 4 + 3] > 0.5)
                red += s.clouds[t * 4], blue += s.clouds[t * 4 + 2];
        return red / blue;
    };
    const double grey = storm_red(0), red = storm_red(1);
    std::fprintf(stderr, "dust: storms' red over blue %.2f over unrusted ground, %.2f over rust\n", grey, red);
    CHECK(grey < 1.4);
    CHECK(red > 2.5);
}

// dust_trails_craters: bright dust lies in tails downwind of the rims of craters
// (Mars's bright streaks), so in the trades, which blow from the east, ground
// goes with what stands within 200 km to its east, and not to its west.
void streaks(Device &device, const std::string &worlds)
{
    rock::RockyDescription d = rocky_description(load_world(worlds + "/twins/mars_twin.toml"));
    d.values["salt"] = 0, d.values["caps"] = 0, d.values["clouds"] = 0, d.values["dust_storms"] = 0;
    const int n = 256;
    const BakedWorld b = rock::bake_rocky(device, d, n);
    auto height_at = [&](double lat, double lon) {
        const FacePoint p = cube_face_point({std::cos(lat) * std::sin(lon), std::sin(lat), std::cos(lat) * std::cos(lon)});
        const int i = std::clamp(int((p.a * 0.5 + 0.5) * n), 0, n - 1), j = std::clamp(int((p.b * 0.5 + 0.5) * n), 0, n - 1);
        return double(b.height[(std::size_t(p.face * n + j) * n + std::size_t(i)) * 4]) / 1000;
    };
    std::vector<double> tone, more_east;
    each_texel(n, [&](std::size_t t, const Vec3 &v, double) {
        const double lat = std::asin(v.y), lon = std::atan2(v.x, v.z), here = b.height[t * 4] / 1000;
        if (std::abs(lat) > 0.35)
            return;
        // What stands over the ground on both its sides, east and west of here.
        double east = 0, west = 0;
        for (double km = 25; km <= 150; km += 15) {
            const double off = km / 3390 / std::cos(lat), past = (km + 60) / 3390 / std::cos(lat);
            east = std::max(east, height_at(lat, lon + off) - std::max(here, height_at(lat, lon + past)));
            west = std::max(west, height_at(lat, lon - off) - std::max(here, height_at(lat, lon - past)));
        }
        tone.push_back(b.albedo[t * 4] * 0.2126 + b.albedo[t * 4 + 1] * 0.7152 + b.albedo[t * 4 + 2] * 0.0722);
        more_east.push_back(std::min(east, 0.3) - std::min(west, 0.3));
    });
    const double r = correlation(tone, more_east);
    std::fprintf(stderr, "streaks: brightness against what stands upwind less what stands downwind, %.2f\n", r);
    CHECK(r > 0.05);   // 0.01 when rims fell between the looks upwind
}

// ice_in_craters: a few degrees short of a dry world's cap, the deep craters
// keep ice (Mars's Korolev, 73 N: cold air pools in them) and the open ground
// has none.
void icy_craters(Device &device, const std::string &worlds)
{
    rock::RockyDescription d = rocky_description(load_world(worlds + "/twins/mars_twin.toml"));
    d.values["salt"] = 0, d.values["clouds"] = 0, d.values["dust_storms"] = 0, d.values["caps"] = 72;
    const int n = 256;
    const BakedWorld b = rock::bake_rocky(device, d, n);
    std::vector<float> h(b.height.size() / 4);
    for (std::size_t t = 0; t < h.size(); t++)
        h[t] = b.height[t * 4] / 1000;
    const std::vector<float> round = box_faces(h, n, 15);
    double deep = 0, deep_ice = 0, open = 0, open_ice = 0;
    each_texel(n, [&](std::size_t t, const Vec3 &v, double) {
        const double lat = std::abs(lat_deg(v));
        if (lat < 62 || lat > 67)
            return;
        const bool ice = std::min({b.albedo[t * 4], b.albedo[t * 4 + 1], b.albedo[t * 4 + 2]}) > 0.4;
        if (round[t] - h[t] > 1)
            deep++, deep_ice += ice;
        else if (round[t] - h[t] < 0.2)
            open++, open_ice += ice;
    });
    std::fprintf(stderr, "icy_craters: ice on %.0f%% of %.0f deep texels, %.1f%% of the open ground\n", 100 * deep_ice / deep,
                 deep, 100 * open_ice / open);
    CHECK(deep > 100);
    CHECK(deep_ice > 0.25 * deep);
    CHECK(open_ice < 0.03 * open);
}

// shell_mesh: an ice shell's cracks are mostly fine ones, a mesh over nearly
// all of it (Europa: ridged plains), with a few broad dark ones across them;
// their share of the ground is the world's, not the bake's size.
void cracks()
{
    // bands_taper: a crack is shut at both tips and never wider than its share.
    for (bool wedge : {false, true}) {
        double widest = 0, at = 0;
        for (int k = 0; k <= 100; k++)
            if (const double w = rock::crack_open(k / 100.0, wedge); w > widest)
                widest = w, at = k / 100.0;
        CHECK(rock::crack_open(0, wedge) == 0 && rock::crack_open(1, wedge) == 0 && widest <= 1);
        CHECK(wedge ? at > 0.8 && widest > 0.8 : at == 0.5 && widest == 1);
    }
    double mean[2] = {}, meshed = 0, bold = 0;
    for (int k = 0; k < 2; k++) {
        rock::Fields f;
        f.n = 128 << k;
        const std::size_t texels = std::size_t(6) * f.n * f.n;
        f.height.assign(texels, 0), f.marks.assign(texels * 4, 0), f.more.assign(texels * 4, 0);
        std::mt19937_64 raw(7);
        auto flat = [&] { return double(raw() >> 11) * 0x1p-53; };
        rock::StampRandom rng{flat, [&] { return std::sqrt(-2 * std::log(1 - flat())) * std::cos(2 * M_PI * flat()); }};
        rock::lineae(f, 1561, 400, rng);
        meshed = bold = 0;
        double all = 0;
        each_texel(f.n, [&](std::size_t t, const Vec3 &, double w) {
            const double s = f.more[t * 4 + 1];
            all += w, mean[k] += s * w, meshed += (s > 0.03) * w, bold += (s > 0.5) * w;
        });
        mean[k] /= all, meshed /= all, bold /= all;
        std::fprintf(stderr, "cracks: at %d, mean stain %.3f, over 0.03 on %.0f%%, over 0.5 on %.1f%%\n", f.n, mean[k],
                     100 * meshed, 100 * bold);
    }
    CHECK(meshed > 0.6);
    CHECK(bold > 0.002);
    CHECK(bold < 0.04);
    CHECK(std::abs(mean[0] / mean[1] - 1) < 0.25);
}

}   // namespace

// night_frost: an airless world with one face to its star keeps frost on its
// dark side, ragged at its edge, and a little past the line where the sun stands
// too low to reach into hollows; none under a sun well up. (Its edge once
// wandered 30 degrees into the day, and was cut off there in a straight line.)
void night_frost(Device &device)
{
    World w;
    w.look = 1, w.name = "locked";
    w.numbers = {{"star.insolation", 2}, {"body.radius_km", 5700}, {"body.gravity", 7.2}, {"composition.atmosphere_bar", 0}};
    const int n = 128;
    double noon = 0, day = 0, line = 0, line_all = 0, night = 0, night_all = 0;
    for (uint32_t seed : {532u, 3u, 5u}) {
        w.seed = seed;
        rock::RockyDescription d = rocky_description(w);
        d.values["tidally_locked"] = 1, d.values["caps"] = 3, d.values["craters"] = 0;
        const BakedWorld iced = rock::bake_rocky(device, d, n);
        d.values["caps"] = 0;
        const BakedWorld bare = rock::bake_rocky(device, d, n);
        each_texel(n, [&](std::size_t t, const Vec3 &v, double a) {
            const double sun = std::asin(std::clamp(v.x, -1.0, 1.0)) * 180 / M_PI;   // how high it stands
            const bool frost = iced.albedo[t * 4] > bare.albedo[t * 4] + 0.05f;
            noon += sun > 25 ? frost * a : 0;
            if (sun > 12)
                day += frost * a;
            else if (sun > -20)
                line += frost * a, line_all += a;
            else if (sun < -50)
                night += frost * a, night_all += a;
        });
    }
    std::fprintf(stderr, "night frost: %.4f sr under a sun over 12 degrees up; over %.2f of the ground about the line and %.2f of the deep night\n", day / 3, line / line_all, night / night_all);
    CHECK(noon == 0);
    CHECK(day / 3 < 0.01);   // a crater's walls shade its floor from a sun up to some 20 degrees high
    CHECK(line / line_all > 0.1 && line / line_all < 0.8);
    CHECK(night / night_all > 0.8);
}

// polar_ice: a dry world's lasting ice is a dome a few km thick that buries the
// craters under it, with dark troughs cut in it; away from it nothing changes.
void polar(Device &device, const std::string &worlds)
{
    rock::RockyDescription d = rocky_description(load_world(worlds + "/twins/mars_twin.toml"));
    d.values["salt"] = 0, d.values["clouds"] = 0, d.values["dust_storms"] = 0, d.values["caps"] = 76;
    const int n = 256;
    const BakedWorld iced = rock::bake_rocky(device, d, n);
    d.values["caps"] = 0;
    const BakedWorld bare = rock::bake_rocky(device, d, n);
    double most = 0, moved = 0, far = 0, all = 0;
    std::vector<float> white;   // the ice's brightness, near the poles
    for (int f : {2, 3})   // the poles' faces
        for (int j = 1; j + 1 < n; j++)
            for (int i = 1; i + 1 < n; i++) {
                const Vec3 v = cube_texel_direction(f, i, j, n);
                const std::size_t t = std::size_t((f * n + j) * n + i) * 4;
                const double lat = std::abs(lat_deg(v)), rise = (iced.height[t] - bare.height[t]) / 1000;
                if (lat < 60)
                    moved = std::max(moved, std::abs(rise)), far++;
                if (lat < 83)
                    continue;
                most = std::max(most, rise), all++;
                white.push_back(iced.albedo[t]);
            }
    std::sort(white.begin(), white.end());
    const float clean = white[white.size() * 9 / 10];
    const double dark = double(std::count_if(white.begin(), white.end(), [&](float v) { return v < 0.9f * clean; })) / all;
    std::fprintf(stderr, "polar_ice: up to %.2f km thick, clean ice %.2f, dusty troughs over %.0f%%\n", most, double(clean),
                 100 * dark);
    CHECK(most > 2 && most < 9);
    CHECK(clean > 0.6 && dark > 0.02 && dark < 0.5);   // at this size the troughs are half faded
    CHECK(far > 0 && moved < 1e-3);
}

// scarce_snow_gathers: a cold world with little water keeps its ice where it is
// coldest and leaves the rest bare, rather than a thin grey film over it all.
void scarce_snow(Device &device)
{
    const int n = 64;
    const BakedWorld w = bake_world(device, parse_world("look = 1\nseed = 17\n[star]\nspectral_type = \"K3\"\ninsolation = 0.504\n"
                                                        "[body]\nradius_km = 6101\ngravity = 6.13\nage_gyr = 7.6\nrotation_hours = 12.5\nobliquity_deg = 6.2\n"
                                                        "[composition]\natmosphere_bar = 0.052\natmosphere = \"n2\"\nwater = 0.0742\ncrust_iron = 18\n", "dusty"), n);
    double all = 0, filmed = 0, icy = 0, low = 0, low_icy = 0, edge = 0;
    std::vector<double> redness;
    each_texel(n, [&](std::size_t t, const Vec3 &d, double a) {
        const double ice = w.detail[t * 4 + 2];
        all += a, icy += a * ice, filmed += ice > 0.15 && ice < 0.6 ? a : 0;
        if (std::abs(lat_deg(d)) < 25)
            low += a, low_icy += a * ice, redness.push_back(w.albedo[t * 4] / w.albedo[t * 4 + 2]);
    });
    for (int f = 0; f < 6; f++)   // the length of its edge, for what it covers: few broad fields, or confetti
        for (int j = 0; j + 1 < n; j++)
            for (int i = 0; i + 1 < n; i++) {
                const std::size_t t = std::size_t((f * n + j) * n + i) * 4;
                const bool here = w.detail[t + 2] > 0.5f;
                edge += (here != (w.detail[t + 6] > 0.5f)) + (here != (w.detail[t + std::size_t(n) * 4 + 2] > 0.5f));
            }
    const double texels = icy / all * 6 * n * n, broken = edge / std::sqrt(texels);
    std::sort(redness.begin(), redness.end());
    std::fprintf(stderr, "scarce_snow: ice %.2f, under 25 degrees %.2f; %.2f of it a film, its edge %.1f times as long as its width; red over blue there %.2f\n", icy / all, low_icy / low,
                 filmed / all, broken, redness[redness.size() / 2]);
    CHECK(filmed / all < 0.25);
    CHECK(icy / all > 0.03 && low_icy / low < 0.1 * icy / all);   // bare ice in dry air lasts where it is coldest (Mars's, by its poles)
    CHECK(broken < 15);
    CHECK(redness[redness.size() / 2] > 1.35);   // its rusty dust, seen
}

// crust_has_relief: rafts of crust on a melt stand at their own heights, with
// ridges where they were pushed together; and what the vents threw out and the
// melt boiled off lies pale on the ground that has stayed solid longest.
void lava_crust(Device &device, const std::string &worlds)
{
    const int n = 256;
    const BakedWorld w = bake_world(device, load_world(worlds + "/catalogue/lava.toml"), n);
    std::vector<double> slope, light, open_slope;
    double glow_max = 0;
    for (std::size_t t = 0; t < w.emission.size(); t += 4)
        glow_max = std::max(glow_max, double(w.emission[t]));
    for (std::size_t t = 0; t < w.normal.size(); t += 4) {
        const double s = std::atan2(std::hypot(w.normal[t], w.normal[t + 1]), w.normal[t + 2]) * 180 / M_PI;
        slope.push_back(s);
        light.push_back(0.2126 * w.albedo[t] + 0.7152 * w.albedo[t + 1] + 0.0722 * w.albedo[t + 2]);
        if (w.emission[t] > 0.2 * glow_max)
            open_slope.push_back(s);
    }
    std::sort(slope.begin(), slope.end()), std::sort(light.begin(), light.end()), std::sort(open_slope.begin(), open_slope.end());
    auto at = [](const std::vector<double> &v, double q) { return v[std::size_t(q * double(v.size() - 1))]; };
    std::fprintf(stderr, "lava_crust: slopes %.2f degrees in the median, %.2f at the 95th; open melt %.2f; albedo %.3f, its palest twentieth %.3f\n",
                 at(slope, 0.5), at(slope, 0.95), at(open_slope, 0.5), at(light, 0.5), at(light, 0.95));
    CHECK(at(slope, 0.5) > 0.3);
    CHECK(at(slope, 0.95) > 1.2);
    CHECK(at(open_slope, 0.5) < at(slope, 0.5));   // a lake lies flat
    CHECK(at(light, 0.95) > 2.5 * at(light, 0.5));
    CHECK(at(light, 0.5) < 0.08);                  // most of it still dark crust
}

// giant_bands: a giant's belts and zones outlast the eddies that stir them.
// Of the variation in Jupiter's brightness within 50 degrees of its equator,
// 0.77 goes with latitude alone on Cassini's map of 2000 and 0.76 on Hubble's
// (OPAL). A pale cold giant's bands show too, though its eddies are as wide.
void giant_bands(Device &device, const std::string &worlds)
{
    const int n = 256;
    struct Bands { double share, contrast; };
    auto bands = [&](const World &world) {
        const BakedWorld w = bake_world(device, world, n);
        std::vector<double> sum(100), area(100);
        double all = 0, mean = 0, square = 0, zonal = 0;
        auto each = [&](auto &&f) {
            each_texel(n, [&](std::size_t t, const Vec3 &d, double a) {
                if (std::abs(lat_deg(d)) < 50)
                    f(std::min(std::size_t(lat_deg(d) + 50), std::size_t(99)), a,
                      0.2126 * w.albedo[t * 4] + 0.7152 * w.albedo[t * 4 + 1] + 0.0722 * w.albedo[t * 4 + 2]);
            });
        };
        each([&](std::size_t k, double a, double l) { sum[k] += a * l, area[k] += a, all += a, mean += a * l; });
        mean /= all;
        each([&](std::size_t k, double a, double l) { square += a * (l - mean) * (l - mean), zonal += a * std::pow(sum[k] / area[k] - mean, 2); });
        return Bands{zonal / square, std::sqrt(zonal / all) / mean};
    };
    const Bands jove = bands(load_world(worlds + "/giants/jupiter.toml"));
    const Bands cold = bands(parse_world("look = 1\nseed = 22\n[star]\nspectral_type = \"K6\"\ninsolation = 0.00995\n[body]\nradius_km = 71492\n"
                                         "gravity = 81.4\nage_gyr = 3.74\nrotation_hours = 16.4\nobliquity_deg = 2.5\ntidally_locked = false\n", "cold"));
    std::fprintf(stderr, "giant_bands: %.2f of Jupiter's variation goes by latitude (%.3f of the mean); a cold pale giant's %.2f (%.3f)\n",
                 jove.share, jove.contrast, cold.share, cold.contrast);
    CHECK(jove.share > 0.70 && jove.share < 0.86);
    CHECK(cold.share > 0.42 && cold.contrast > 0.07);
}

// hot_night: a giant hot enough for clouds of rock is dark on its night side,
// as those clouds' tops are near 1100 K whatever lies below (Keating et al.
// 2019; Gao and Powell 2021), and glows red where they part.
void hot_night(Device &device, const std::string &worlds)
{
    const int n = 256;
    const BakedWorld w = bake_world(device, load_world(worlds + "/catalogue/hot_jupiter.toml"), n);
    std::vector<std::pair<double, double>> glow;   // red light, solid angle
    double all = 0, red = 0, green = 0;
    each_texel(n, [&](std::size_t t, const Vec3 &, double a) {
        glow.push_back({w.emission[t * 4], a}), all += a, red += a * w.emission[t * 4], green += a * w.emission[t * 4 + 1];
    });
    std::sort(glow.begin(), glow.end());
    const double most = glow[glow.size() * 99 / 100].first;
    double dark = 0, open = 0;
    for (const auto &[g, a] : glow)
        dark += g < 0.05 * most ? a : 0, open += g > 0.3 * most ? a : 0;
    std::fprintf(stderr, "hot_night: %.2f of it dark, %.2f open and glowing (%.3f), red over green %.1f\n", dark / all, open / all, most, red / green);
    CHECK(dark / all > 0.5);
    CHECK(open / all > 0.04 && open / all < 0.25);
    CHECK(red > 1.5 * green);
}

void floes(Device &device, const std::string &worlds)
{
    // ice_breaks_into_floes: along the edge of a sea's ice each place is ice or
    // water, floe by floe, not an even grey between.
    const int n = 512;
    World world = load_world(worlds + "/catalogue/eyeball.toml");
    world.numbers["rock.clouds"] = 0;
    const BakedWorld w = bake_world(device, world, n);
    std::vector<float> sea(w.detail2.size() / 4), ice(sea.size());
    for (std::size_t t = 0; t < sea.size(); t++) {
        const float *c = &w.albedo[t * 4];
        const double light = 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2];
        sea[t] = w.detail2[t * 4 + 1], ice[t] = float(light > 0.45);
    }
    // The edge: where both open water and ice lie within ~150 km.
    const std::vector<float> water = box_faces(sea, n, 15), white = box_faces(ice, n, 15);
    double edge = 0, between = 0;
    each_texel(n, [&](std::size_t t, const Vec3 &, double a) {
        if (water[t] > 0.2 && white[t] > 0.2 && water[t] + white[t] > 0.6)
            edge += a, between += a * (sea[t] > 0.15 && sea[t] < 0.85);
    });
    std::fprintf(stderr, "floes: the ice's edge is %.4f of the sphere, %.2f of it neither ice nor water\n", edge / (4 * M_PI), between / edge);
    CHECK(edge > 0.02);
    CHECK(between / edge < 0.3);   // 0.83 as an even fade; the floes' own outlines are about 0.2 of it at this size
}

// frozen_sea: a sea frozen over is not one flat white. Where more ice goes to
// vapour than falls as snow, bare blue ice shows (0.57 in clear light, snow
// 0.80: Dadic et al. 2013), it is cracked from end to end, and its
// ridges stand up in low sun.
void frozen_sea(Device &device, const std::string &worlds)
{
    const int n = 256;
    World world = load_world(worlds + "/catalogue/snowball.toml");
    world.numbers["rock.clouds"] = 0;
    const BakedWorld w = bake_world(device, world, n);
    world.numbers["rock.ice_cracks"] = 0;
    const BakedWorld whole = bake_world(device, world, n);
    // The sea's level: the height most of the world lies at.
    std::vector<float> h;
    for (std::size_t t = 0; t < whole.height.size(); t += 4)
        h.push_back(whole.height[t]);
    std::sort(h.begin(), h.end());
    const float level = h[h.size() / 4];
    double sea = 0, blue = 0, sloped = 0, cracked = 0, land = 0, moved = 0, bare = 0, open = 0;
    each_texel(n, [&](std::size_t t, const Vec3 &, double a) {
        const float *c = &w.albedo[t * 4], *was = &whole.albedo[t * 4];
        const double light = 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2], before = 0.2126 * was[0] + 0.7152 * was[1] + 0.0722 * was[2];
        if (std::abs(whole.height[t * 4] - level) > 400) {
            land += a, moved = std::max(moved, double(std::abs(w.height[t * 4] - whole.height[t * 4])));
            return;
        }
        sea += a, open += a * w.detail2[t * 4 + 1];
        if (light > 0.52 && light < 0.65 && c[2] > 1.1 * c[0])
            blue += a, bare += a * light;
        sloped += std::hypot(w.normal[t * 4], w.normal[t * 4 + 1]) > 0.01 ? a : 0;
        cracked += light < 0.52 && light < 0.8 * before ? a : 0;   // darker than bare ice
    });
    std::fprintf(stderr, "frozen_sea: %.2f of the world; %.2f of it bare blue ice (%.2f), %.2f cracked, %.2f sloping; land moved %.0f m\n", sea / (sea + land),
                 blue / sea, bare / blue, cracked / sea, sloped / sea, moved);
    std::fprintf(stderr, "frozen_sea: %.4f of it open water\n", open / sea);
    CHECK(open / sea < 1e-4);   // no lone pool stays open in a sea frozen for good
    CHECK(sea > land);
    CHECK(blue / sea > 0.08 && blue / sea < 0.45);
    CHECK(std::abs(bare / blue - 0.57) < 0.06);
    CHECK(cracked / sea > 0.03 && cracked / sea < 0.30);
    CHECK(sloped / sea > 0.15);
    CHECK(moved == 0);
}

int main(int argc, char **argv)
{
    const std::string worlds = argc > 1 ? argv[1] : "worlds", part = argc > 2 ? argv[2] : "";
    auto on = [&](const char *p) { return part.empty() || part == p; };
    if (on("salt"))
        old_sea();
    if (on("mare"))
        mare();
    if (on("plumes"))
        paterae(), plumes();
    if (on("cracks"))
        cracks();
    std::unique_ptr<Device> device;
    try {
        device = Device::create_headless();
    } catch (const GpuError &e) {
        std::fprintf(stderr, "look: GPU part skipped, %s\n", e.what());
        return g_failures ? 1 : 77;
    }
    if (on("monsoon"))
        monsoon(*device);
    if (on("locked"))
        locked(*device, worlds), locked_shape(*device, worlds);
    if (on("islands"))
        islands(*device, worlds);
    if (on("deep_sea"))
        deep_sea(*device, worlds);
    if (on("salt"))
        salt(*device, worlds);
    if (on("lava"))
        lava(*device, worlds);
    if (on("scarce_snow"))
        scarce_snow(*device);
    if (on("lava_crust"))
        lava_crust(*device, worlds);
    if (on("giant_bands"))
        giant_bands(*device, worlds);
    if (on("hot_night"))
        hot_night(*device, worlds);
    if (on("floes"))
        floes(*device, worlds);
    if (on("frozen_sea"))
        frozen_sea(*device, worlds);
    if (on("cloud_edges"))
        cloud_edges(*device, worlds);
    if (on("locked_clouds"))
        noon_air(), locked_clouds(*device, worlds);
    if (on("cloud_systems"))
        cloud_systems(*device, worlds);
    if (on("weather_seed"))
        weather_seed(*device, worlds);
    if (on("weather"))
        weather(*device);
    if (on("clouds"))
        clouds(*device, worlds);
    if (on("icy_craters"))
        icy_craters(*device, worlds);
    if (on("night_frost"))
        night_frost(*device);
    if (on("polar"))
        polar(*device, worlds);
    if (on("ice_lakes"))
        ice_lakes(*device, worlds);
    if (on("cool_thin_seas"))
        cool_seas(*device, true);
    if (on("cold_hazy"))
        cold_hazy(*device, worlds);
    if (on("cool_seas"))
        cool_seas(*device, false);
    if (on("sand"))
        sand(*device, worlds, false);
    if (on("no_sand"))
        sand(*device, worlds, true);
    if (on("dust"))
        dust(*device, worlds);
    if (on("streaks"))
        streaks(*device, worlds);
    if (on("slopes"))
        slopes(*device, worlds);
    if (on("small_seas"))
        small_seas(*device, worlds);
    if (on("materials"))
        materials(*device, worlds);
    return test_result("look");
}
