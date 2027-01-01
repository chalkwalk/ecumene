// Rocky worlds (src/rock/): the noise lattice's prefilter interpolates as
// scipy's does; on the GPU (skipped, 77, without one), craters stamped in
// levels give exactly what stamping them one by one gives, bakes repeat, a
// small bake has the large one's terrain, and the maps are well formed.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <string>
#include <vector>

#include <cstdint>

#include "check.hpp"
#include "core/bake.hpp"
#include "core/cube.hpp"
#include "core/world.hpp"
#include "rock/basement.hpp"
#include "rock/history.hpp"
#include "rock/impacts.hpp"
#include "rock/plates.hpp"
#include "rock/rocky.hpp"

using namespace ecumene;

namespace {

// The climate in the bake (Task 3 of the climate plan): the Earth twin at
// other sunlight, tilts and days, through the world file's path.
rock::RockyDescription earth_at(const std::string &worlds, double insolation, double obliquity = 23.44,
                                double rotation_h = 23.93)
{
    World w = load_world(worlds + "/twins/earth_twin.toml");
    w.numbers["star.insolation"] = insolation;
    w.numbers["body.obliquity_deg"] = obliquity;
    w.numbers["body.rotation_hours"] = rotation_h;
    return rocky_description(w);
}

// The area share, over the texels whose |latitude| (degrees) is below below_deg,
// of the ice channel of the detail mask (land ice, snow and sea ice).
double ice_area(const BakedWorld &w, int n, double below_deg = 91)
{
    double s = 0, a = 0;
    for (int f = 0, t = 0; f < 6; f++)
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++, t++) {
                const Vec3 d = cube_texel_direction(f, i, j, n);
                if (std::abs(std::asin(std::clamp(d.y, -1.0, 1.0))) * 180 / M_PI >= below_deg)
                    continue;
                const double wt = cube_texel_solid_angle(i, j, n);
                s += wt * w.detail[std::size_t(t) * 4 + 2];
                a += wt;
            }
    return s / a;
}

uint64_t fnv(const std::vector<float> &v, uint64_t h = 1469598103934665603ull)
{
    const auto *p = reinterpret_cast<const unsigned char *>(v.data());
    for (std::size_t k = 0; k < v.size() * sizeof(float); k++)
        h = (h ^ p[k]) * 1099511628211ull;
    return h;
}

// The Moon at 96 before the climate stage (no water: untouched by it).
constexpr uint64_t CLIMATE_OFF_GOLDEN = 0x37e4d2b7bdd3a94cull;   // its lava covers the share asked, over the lowest passes (2026-12-30; was 0x98b205f60cad6555): its maria roll and buckle (2026-12-30; was 0x5dda297351ff2dee): worn-out craters under the counted ones, their new shapes, lava in basins alone (2026-12-29; was 0x04db1102a2d32f60): airless ground reddens (albedo only; was 0x60cc514ff4564189: the caps' code moved the albedo's rounding (4e-7 of it; was 0x635ccc86d2882acf: maria by batches, at one level against the ground (was 0x009c26d2cc3f7ee9: impacts in time, Task 6: gardening by size, craters to a texel (Task 4: 0xc569f4b01db4fad5; Task 2: 0xdd39aacf2649051e; was 0x4faec2bed5e31d3a))))

// The mean luminance of the land texels mostly under plants (grass and forest).
double plant_luminance(const BakedWorld &w)
{
    double s = 0, c = 0;
    for (std::size_t t = 0; t < w.albedo.size() / 4; t++)
        if (w.detail[t * 4 + 3] + w.detail2[t * 4] > 0.5) {
            const float *a = &w.albedo[t * 4];
            s += 0.2126 * a[0] + 0.7152 * a[1] + 0.0722 * a[2];
            c += 1;
        }
    return c > 0 ? s / c : 0;
}

// Life tuned to its world's climate (Task 4): on a cold Earth that stays open
// (0.88 of the sunlight; it was 0.92 until 2026-12-26, when ice stopped running away so easily), low dark mats; on a hot one, sparse pale plants; none without liquid water.
void life_tests(Device &device, const std::string &worlds)
{
    const int n = 128;
    rock::RockyStats se, sc, sh, sn;
    const BakedWorld earth = rock::bake_rocky(device, earth_at(worlds, 1.0), n, &se),
                     cold = rock::bake_rocky(device, earth_at(worlds, 0.88), n, &sc),
                     hot = rock::bake_rocky(device, earth_at(worlds, 1.5), n, &sh);
    rock::RockyDescription none = earth_at(worlds, 1.0);
    none.values["boiling_k"] = 0;   // no liquid at the surface's pressure, on an otherwise warm world
    rock::bake_rocky(device, none, 64, &sn);
    std::fprintf(stderr,
                 "life: Earth %.1f K plants %.3f (lum %.3f); cold %.1f K plants %.3f (lum %.3f); hot %.1f K plants %.3f "
                 "(lum %.3f); no liquid plants %.3f\n",
                 se.climate_mean_k, se.plant_share, plant_luminance(earth), sc.climate_mean_k, sc.plant_share,
                 plant_luminance(cold), sh.climate_mean_k, sh.plant_share, plant_luminance(hot), sn.plant_share);
    std::fprintf(stderr, "life: cold world: ice %.3f of the world, desert %.3f of the land, land ice %.3f km\n",
                 sc.ice_share, sc.desert_share, sc.land_ice_km);
    // life_earth: 0.67 since cool land needs less rain than hot (2026-12-27; 0.59
    // before, and 0.50 before its climate was a map). Earth's vegetated share of its ice-free land is ~0.6-0.7.
    CHECK(std::abs(se.plant_share - 0.67) < 0.05);
    // life_regimes
    auto open_plants = [](const BakedWorld &w) {   // plants' share of the land free of ice
        double p = 0, open = 0;
        for (std::size_t t = 0; t < w.detail.size() / 4; t++) {
            const float *m1 = &w.detail[t * 4], *m2 = &w.detail2[t * 4];
            if (m2[1] > 0.5)
                continue;   // open sea
            p += m1[3] + m2[0];
            open += m1[0] + m1[1] + m1[3] + m2[0];
        }
        return p / std::max(open, 1e-9);
    };
    std::fprintf(stderr, "life: plants' share of ice-free land, Earth %.3f, cold %.3f\n", open_plants(earth), open_plants(cold));
    CHECK(sc.climate_mean_k < 275 && open_plants(cold) > 0.15);   // 0.20 at 271 K: only near the equator
    CHECK(plant_luminance(cold) < plant_luminance(earth));
    // bedded_rock: sea beds and half the mountain belts lie in beds; most other rock doesn't.
    double rock = 0, bedded = 0;
    for (std::size_t t = 0; t < earth.detail.size() / 4; t++) {
        const double share = earth.detail2[t * 4 + 3];
        CHECK(share >= 0 && share <= 1);
        rock += earth.detail[t * 4], bedded += earth.detail[t * 4] * share;
    }
    std::fprintf(stderr, "life: %.2f of Earth's bare rock lies in beds\n", bedded / rock);
    CHECK(bedded > 0.15 * rock && bedded < 0.65 * rock);
    // life_hot
    CHECK(sh.climate_mean_k > 315 && sh.plant_share > 0.05);
    CHECK(plant_luminance(hot) > plant_luminance(earth));
    auto forest = [](const BakedWorld &w) {   // forest's share of what grows
        double f = 0, g = 0;
        for (std::size_t t = 0; t < w.detail.size() / 4; t++) {
            f += w.detail2[t * 4];
            g += w.detail[t * 4 + 3];
        }
        return f / std::max(f + g, 1e-9);
    };
    std::fprintf(stderr, "life: forest's share of plants, Earth %.3f, hot %.3f\n", forest(earth), forest(hot));
    // Heat thins the trees (to 0.54 of Earth's share at 321 K). Was < 0.5 while
    // a hot world's demand ran away and dried it out too (until 2026-12-24).
    CHECK(forest(hot) < 0.65 * forest(earth));
    // life_none
    CHECK(sn.plant_share == 0);
}

// The world on a grid of latitude (1 degree) and longitude (2): each cell's
// shares of sea (below the bake's sea level), ice (on sea or land) and plants.
struct LatLon {
    static constexpr int ROWS = 180, COLS = 180;
    std::vector<double> sea, ice, plants, n;
    double at(const std::vector<double> &v, int r, int c) const
    {
        const auto k = std::size_t(r * COLS + c);
        return n[k] > 0 ? v[k] / n[k] : -1;
    }
};

LatLon lat_lon(const BakedWorld &w, double sea_km)
{
    LatLon g;
    const std::size_t cells = std::size_t(LatLon::ROWS * LatLon::COLS);
    g.sea.assign(cells, 0), g.ice.assign(cells, 0), g.plants.assign(cells, 0), g.n.assign(cells, 0);
    const int n = w.size;
    for (int f = 0, t = 0; f < 6; f++)
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++, t++) {
                const Vec3 d = cube_texel_direction(f, i, j, n);
                const double lat = std::asin(std::clamp(d.y, -1.0, 1.0)) * 180 / M_PI, lon = std::atan2(d.z, d.x);
                const int r = std::clamp(int(lat + 90), 0, LatLon::ROWS - 1),
                          c = std::clamp(int((lon + M_PI) / (2 * M_PI) * LatLon::COLS), 0, LatLon::COLS - 1);
                const auto k = std::size_t(r * LatLon::COLS + c), u = std::size_t(t);
                g.sea[k] += w.height[u * 4] < sea_km * 1000 + 1 ? 1 : 0;
                g.ice[k] += w.detail[u * 4 + 2];
                g.plants[k] += w.detail[u * 4 + 3] + w.detail2[u * 4];
                g.n[k] += 1;
            }
    return g;
}

// Ice and plants across longitude (Task 5): the sea-ice edge is shaped by the
// gyres and frayed by eddies, not a line of latitude; and adapted life still
// needs a summer that thaws, so a polar desert fringes the land ice.
// The spread, in degrees, of the first icy open sea going poleward from open
// water, across the northern columns; and how many columns have one.
std::pair<double, std::size_t> sea_ice_edge_spread(const LatLon &g)
{
    std::vector<double> edge;
    for (int c = 0; c < LatLon::COLS; c++)
        for (int r = 90; r < LatLon::ROWS; r++)
            if (g.at(g.sea, r, c) > 0.9 && g.at(g.ice, r, c) > 0.5) {
                if (r > 90 && g.at(g.sea, r - 1, c) > 0.9 && g.at(g.ice, r - 1, c) < 0.5)
                    edge.push_back(r - 90);
                break;
            }
    double m = 0, v = 0;
    for (double e : edge)
        m += e / double(edge.size());
    for (double e : edge)
        v += (e - m) * (e - m) / double(edge.size());
    return {std::sqrt(v), edge.size()};
}

void longitude_tests(Device &device, const std::string &worlds)
{
    rock::RockyStats st, se;
    const BakedWorld cold = rock::bake_rocky(device, earth_at(worlds, 0.9), 128, &st);
    const BakedWorld earth = rock::bake_rocky(device, earth_at(worlds, 1.0), 128, &se);
    const LatLon g = lat_lon(cold, st.sea_level_km), ge = lat_lon(earth, se.sea_level_km);
    const auto [sd_cold, n_cold] = sea_ice_edge_spread(g);
    const auto [sd_earth, n_earth] = sea_ice_edge_spread(ge);
    // plants_need_thaw: ice-free land just equatorward of land ice, against all ice-free land.
    double fringe = 0, fringe_n = 0, open = 0, open_n = 0;
    for (int r = 1; r < LatLon::ROWS - 3; r++)
        for (int c = 0; c < LatLon::COLS; c++) {
            if (g.n[std::size_t(r * LatLon::COLS + c)] == 0 || g.at(g.sea, r, c) > 0.1 || g.at(g.ice, r, c) > 0.2)
                continue;
            open += g.at(g.plants, r, c), open_n += 1;
            const int pole = r >= 90 ? 1 : -1;
            for (int k = 1; k <= 2; k++) {
                const int q = r + pole * k;
                if (q >= 0 && q < LatLon::ROWS && g.at(g.sea, q, c) < 0.1 && g.at(g.ice, q, c) > 0.8) {
                    fringe += g.at(g.plants, r, c), fringe_n += 1;
                    break;
                }
            }
        }
    std::fprintf(stderr,
                 "longitude: sea-ice edge spread, Earth %.2f deg (%zu columns), cold %.2f deg (%zu); plants on the "
                 "cold world's land-ice fringe %.3f (%g cells), all its ice-free land %.3f\n",
                 sd_earth, n_earth, sd_cold, n_cold, fringe / std::max(fringe_n, 1.0), fringe_n, open / std::max(open_n, 1.0));
    CHECK(n_earth > 20 && sd_earth > 3);
    CHECK(n_cold > 20 && sd_cold > 1.5);
    // CAVM: a July mean of 3-7 C (an ice sheet's margin) is 5-50% cover.
    CHECK(fringe_n > 10 && fringe / fringe_n < 0.4);
}

// A held history (BakeOptions::held_history, for sweeps of the climate): two
// bakes at other sunlight share one terrain, where without it the rain's
// erosion differs; the climate still differs. Dry land is compared: the sea's
// surface moves with the ice, and lakes fill and dry with the rain.
void held_history_tests(Device &device, const std::string &worlds)
{
    const int n = 64;
    auto land_diff = [&](const BakedWorld &a, const BakedWorld &b, double sea_a, double sea_b) {
        double worst = 0;
        for (std::size_t t = 0; t < a.height.size() / 4; t++)
            if (a.height[t * 4] > sea_a * 1000 + 50 && b.height[t * 4] > sea_b * 1000 + 50 &&
                a.detail2[t * 4 + 1] < 0.5 && b.detail2[t * 4 + 1] < 0.5)
                worst = std::max(worst, double(std::abs(a.height[t * 4] - b.height[t * 4])));
        return worst;
    };
    rock::RockyStats s1, s2, f1, f2;
    rock::History held;
    const BakedWorld cool = rock::bake_rocky(device, earth_at(worlds, 0.95), n, &s1, false, &held);
    const BakedWorld warm = rock::bake_rocky(device, earth_at(worlds, 1.15), n, &s2, false, &held);
    const BakedWorld cool_free = rock::bake_rocky(device, earth_at(worlds, 0.95), n, &f1);
    const BakedWorld warm_free = rock::bake_rocky(device, earth_at(worlds, 1.15), n, &f2);
    const double held_d = land_diff(cool, warm, s1.sea_level_km, s2.sea_level_km),
                 free_d = land_diff(cool_free, warm_free, f1.sea_level_km, f2.sea_level_km);
    std::fprintf(stderr, "held_history: land differs by %.3f m held, %.1f m free; mean %.1f K vs %.1f K\n", held_d, free_d,
                 s1.climate_mean_k, s2.climate_mean_k);
    CHECK(!held.height.empty());
    CHECK(cool.detail2.size() == cool.height.size() && warm.detail2.size() == cool.height.size());
    CHECK(held_d < 1e-3 && free_d > 1);
    CHECK(s2.climate_mean_k > s1.climate_mean_k + 10);
    CHECK(land_diff(cool, cool_free, s1.sea_level_km, f1.sea_level_km) < 1e-3);   // the first bake is a plain one
}

// The review's fixes. snowball_bright: a world the model ices over is bright,
// as its ice is (~0.7), not scaled down to the bare ground's rock.albedo;
// Earth's ground keeps rock.albedo and its ice is bright.
// held_history_keyed: a held history stands in only for the world it was
// made from; another seed gets its own.
void review_fix_tests(Device &device, const std::string &worlds)
{
    const int n = 64;
    auto lum = [&](const BakedWorld &w) {
        double s = 0;
        for (std::size_t t = 0; t < w.albedo.size() / 4; t++)
            s += 0.2126 * w.albedo[t * 4] + 0.7152 * w.albedo[t * 4 + 1] + 0.0722 * w.albedo[t * 4 + 2];
        return s / double(w.albedo.size() / 4);
    };
    rock::RockyStats sb, se;
    const BakedWorld ball = rock::bake_rocky(device, earth_at(worlds, 0.8), n, &sb),
                     earth = rock::bake_rocky(device, earth_at(worlds, 1.0), n, &se);
    std::fprintf(stderr, "snowball_bright: albedo snowball %.3f (ice %.2f), Earth %.3f (ice %.2f)\n", lum(ball),
                 sb.ice_share, lum(earth), se.ice_share);
    CHECK(sb.ice_share > 0.95 && lum(ball) > 0.55 && lum(ball) < 0.8);
    // Earth: its bare ground keeps rock.albedo 0.12; each 1% of ice at ~0.7 adds
    // ~0.006 (16% of it before 2026-12-26, a few now), and its sea is darker.
    CHECK(lum(earth) > 0.08 && lum(earth) < 0.2);

    rock::History held;
    rock::RockyStats s1, s2, s3;
    rock::RockyDescription other = earth_at(worlds, 1.0);
    other.seed += 17;
    rock::bake_rocky(device, earth_at(worlds, 1.0), n, &s1, false, &held);
    const BakedWorld via_held = rock::bake_rocky(device, other, n, &s2, false, &held);
    const BakedWorld own = rock::bake_rocky(device, other, n, &s3);
    double worst = 0;
    for (std::size_t t = 0; t < own.height.size() / 4; t++)
        worst = std::max(worst, double(std::abs(own.height[t * 4] - via_held.height[t * 4])));
    std::fprintf(stderr, "held_history_keyed: another seed through a held history differs from its own by %.3f m\n", worst);
    CHECK(worst < 1e-3);
}

rock::RockyDescription twin(const std::string &worlds, const std::string &name,
                            const std::map<std::string, double> &set = {})
{
    World w = load_world(worlds + "/twins/" + name + "_twin.toml");
    for (const auto &[k, v] : set)
        w.numbers[k] = v;
    return rocky_description(w);
}

// Impacts in time (Task 2): craters from the lunar flux, kept by the age of
// the surface they land on, through the air.
void impacts_tests(Device &device, const std::string &worlds)
{
    const int n = 256;
    // moon_like: the highlands saturated (Head et al. 2010 count ~5200 over
    // 20 km), the maria a few times fewer, rays on the young.
    rock::RockyStats m;
    rock::bake_rocky(device, twin(worlds, "moon"), n, &m);
    const double area = 4 * M_PI * 1737.0 * 1737.0;
    const double high = std::max(1 - m.lowland_share, 1e-9) * area, low = std::max(m.lowland_share, 1e-9) * area;
    const double expect = rock::craters_per_km2(20, 4.5, 1, 2) * high;
    const double d_high = (m.craters_20km - m.craters_20km_lowland) / high, d_low = m.craters_20km_lowland / low;
    std::fprintf(stderr,
                 "moon_like: %d over 20 km (expected ~%.0f on the highlands), lowland share %.2f, density highland "
                 "%.2e lowland %.2e, bright %d\n",
                 m.craters_20km, expect, m.lowland_share, d_high, d_low, m.bright);
    CHECK(m.craters_20km > expect / 2 && m.craters_20km < expect * 2);
    CHECK(m.lowland_share > 0.02 && d_low <= d_high / 3);
    CHECK(m.bright > 0);
    // moon_hard: the Moon's regolith is metres, its breccia lenses thin
    // beside a 20 km crater's depth: its big craters strike hard targets.
    std::fprintf(stderr, "moon_hard: mean target softness over 20 km %.2f\n", m.soft_mean);
    CHECK(m.soft_mean < 0.2);

    // venus_count: ~1000 craters, half or so over 20 km; none under ~3 km.
    rock::RockyStats v;
    rock::bake_rocky(device, twin(worlds, "venus"), n, &v);
    std::fprintf(stderr, "venus_count: %d over 20 km, surface %.2f Gyr, smallest the air allows %.2f km\n",
                 v.craters_20km, v.surface_age_gyr, v.smallest_air_km);
    CHECK(v.craters_20km >= 150 && v.craters_20km <= 700);
    CHECK(std::abs(v.smallest_air_km / 3 - 1) < 0.1);

    // earth_seafloor: no crater on the young sea floor.
    rock::RockyStats e;
    rock::bake_rocky(device, twin(worlds, "earth"), n, &e);
    std::fprintf(stderr, "earth_seafloor: %d over 20 km, %d on sea floor under 200 Myr, of %d that struck it\n",
                 e.craters_20km, e.craters_20km_young_sea, e.young_sea_landed);
    // The deep sea filters impactors as thick air does: a real share of those
    // striking it leave no crater (Davison & Collins 2007: the ocean floor
    // should still hold more craters than found, so not all of them).
    CHECK(e.young_sea_landed > 0 && e.craters_20km_young_sea <= 0.7 * e.young_sea_landed);

    // earth_count: a few dozen big worn structures survive (Earth's record:
    // ~70 known over 20 km, Earth Impact Database), drawn and carved.
    std::fprintf(stderr, "earth_count: %d drawn + %d carved over 20 km\n", e.craters_20km, e.carved_alive);
    CHECK(e.craters_20km + e.carved_alive >= 10 && e.craters_20km + e.carved_alive <= 100);

    // mars_dichotomy: the southern highlands several times as cratered as the
    // northern plains (Tanaka et al. 2014: the north resurfaced ~3.6 Gyr ago).
    rock::RockyStats ma;
    rock::bake_rocky(device, twin(worlds, "mars"), n, &ma);
    const double low_share = std::clamp(ma.lowland_share, 1e-6, 1 - 1e-6);
    const double high_d = (ma.craters_20km - ma.craters_20km_lowland) / (1 - low_share),
                 low_d = ma.craters_20km_lowland / low_share;
    std::fprintf(stderr, "mars_dichotomy: %d over 20 km, %d on the lowlands (%.2f of the surface); density ratio %.1f\n",
                 ma.craters_20km, ma.craters_20km_lowland, ma.lowland_share, high_d / std::max(low_d, 1e-9));
    CHECK(ma.lowland_share > 0.1 && high_d >= 3 * low_d);

    // age_monotone_bake: an older Mercury never has fewer (beyond the draw's
    // noise), and most of its craters come in its system's first Gyr, the
    // heavy bombardment (a young system's flux, not the last Gyr of an old one).
    // The surface is held as old as its system: the flux alone (a young,
    // hot Mercury is otherwise still resurfacing, and its count is its lava's).
    int last = -1, first = -1;
    for (double age : {0.3, 1.0, 2.0, 3.0, 4.5}) {
        rock::RockyStats s;
        rock::bake_rocky(device, twin(worlds, "mercury", {{"body.age_gyr", age}, {"rock.surface_age_gyr", age}}), 64, &s);
        std::fprintf(stderr, "age_monotone_bake: Mercury at %.1f Gyr: %d over 20 km\n", age, s.craters_20km);
        CHECK(s.craters_20km >= 0.9 * last);
        if (age == 1.0)
            first = s.craters_20km;
        last = s.craters_20km;
    }
    CHECK(last > 0 && first >= 0.8 * last);

    // record_bounded: a world 20000 km across keeps its record in hand.
    rock::RockyStats b;
    const auto t0 = std::chrono::steady_clock::now();
    rock::bake_rocky(device, twin(worlds, "mercury", {{"body.radius_km", 20000}, {"body.gravity", 12}, {"rock.surface_age_gyr", 4.5}}), 64, &b);
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::fprintf(stderr, "record_bounded: %d in the record, bake %.1f s\n", b.record_size, secs);
    CHECK(b.record_size > 0 && b.record_size <= 400000);
    CHECK(secs < 20);
}

// The angle between two unit directions.
double arc(const Vec3 &a, const Vec3 &b) { return std::acos(std::clamp(a.x * b.x + a.y * b.y + a.z * b.z, -1.0, 1.0)); }

// The most inland point of a history's land: the land texel farthest from the sea.
// (and as far from the plates' boundaries, today's and the basement's, whose
// belts would lift or split it)
Vec3 most_inland(const rock::History &h, int n, const rock::Plates &p, const rock::Plates &old)
{
    std::vector<Vec3> land, sea;
    std::vector<double> edge;
    for (int f = 0, t = 0; f < 6; f++)
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++, t++) {
                const bool wet = double(h.height[std::size_t(t)]) < h.sea_km;
                if (wet && t % 7 == 0)
                    sea.push_back(cube_texel_direction(f, i, j, n));
                else if (!wet && t % 23 == 0)
                    land.push_back(cube_texel_direction(f, i, j, n)), edge.push_back(std::min(p.to_boundary_km[std::size_t(t)], old.to_boundary_km[std::size_t(t)]) / 6371);
            }
    Vec3 best{0, 1, 0};
    double far = -1;
    for (std::size_t k = 0; k < land.size(); k++) {
        const Vec3 &l = land[k];
        double near = edge[k];
        for (const Vec3 &w : sea)
            near = std::min(near, arc(l, w));
        if (near > far)
            far = near, best = l;
    }
    return best;
}

// The big craters carved into the history (Task 3): an old basin on a wet
// plate world fills with sediment and wears down; with no erosion it stays
// fresh. (No river need breach its rim: at six inland spots none did.) A held history re-runs when the impacts change.
void carve_tests(Device &device, const std::string &worlds)
{
    const int n = 128;
    rock::History first;
    rock::bake_rocky(device, twin(worlds, "earth"), n, nullptr, false, &first);
    const rock::RockyDescription plain = twin(worlds, "earth");
    const rock::Grid g = rock::make_grid(n, 6371);
    const double continents = plain.values.at("continents");
    const Vec3 c = most_inland(first, n, rock::make_plates(g, uint32_t(plain.seed), continents),
                               rock::make_plates(g, uint32_t(plain.seed) ^ rock::BASEMENT_SEED, continents));
    const double r_km = 300, R = 6371, r = r_km / R;
    auto carved = [&](const std::map<std::string, double> &set, double clock, rock::History &h) {
        rock::RockyDescription d = twin(worlds, "earth", set);
        d.test_carves.push_back({c, r_km, clock});
        rock::bake_rocky(device, d, n, nullptr, false, &h);
    };
    // A basin 150 Myr old (in pass 2) fills and wears; one 700 Myr old
    // (the basement's epoch) is worn nearly flat on a wet world, as Earth's are.
    rock::History wet, dry;
    carved({}, 50, wet);
    double in = 0, in_n = 0, ring = 0, ring_n = 0;
    for (int f = 0, t = 0; f < 6; f++)
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++, t++) {
                const double a = arc(cube_texel_direction(f, i, j, n), c) / r;
                const auto u = std::size_t(t);
                // Fill: loose sediment, or sedimentary rock at the surface (sediment past 0.3 km is rock).
                const double fill = wet.sediment[u] + (wet.state.rock[u] == uint8_t(rock::Rock::Sedimentary) ? 0.3 : 0);
                if (a < 0.8)
                    in += fill, in_n++;
                else if (a > 1.5 && a < 2.5)
                    ring += fill, ring_n++;
            }
    double sed_max = 0, sedrock_in = 0, sedrock_ring = 0, h_in = 0, h_ring = 0;
    for (int f = 0, t = 0; f < 6; f++)
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++, t++) {
                const auto u = std::size_t(t);
                const double a = arc(cube_texel_direction(f, i, j, n), c) / r;
                sed_max = std::max(sed_max, double(wet.sediment[u]));
                const bool sr = wet.state.rock[u] == uint8_t(rock::Rock::Sedimentary);
                if (a < 0.8)
                    sedrock_in += sr, h_in += wet.height[u];
                else if (a > 1.5 && a < 2.5)
                    sedrock_ring += sr, h_ring += wet.height[u];
            }
    std::fprintf(stderr, "basin probe: sediment max %.4f km; sedimentary rock inside %.2f, around %.2f; height inside %.2f, around %.2f km; sea %.2f\n",
                 sed_max, sedrock_in / std::max(in_n, 1.0), sedrock_ring / std::max(ring_n, 1.0), h_in / std::max(in_n, 1.0),
                 h_ring / std::max(ring_n, 1.0), wet.sea_km);
    const double s_in = in / std::max(in_n, 1.0), s_ring = ring / std::max(ring_n, 1.0);
    std::fprintf(stderr, "basin_fill: sediment inside %.4f km, around %.4f km\n", s_in, s_ring);
    CHECK(s_in > 2 * s_ring);
    // basin_worn: rain takes it down (0.59 to 0.82 of its fresh depth left, over six inland spots).
    bool worn = false;
    for (const rock::Carved &b : wet.carved)
        if (b.fresh_depth_km > 2.5) {
            std::fprintf(stderr, "basin_worn: relief %.2f of %.2f km\n", b.end_relief_km, b.fresh_depth_km);
            worn = b.end_relief_km < 0.85 * b.fresh_depth_km;
        }
    CHECK(worn);
    carved({{"rock.erosion", 0}}, -500, dry);
    CHECK(dry.carved.size() == 1);
    if (dry.carved.size() == 1) {
        std::fprintf(stderr, "basin_fresh_dry: relief %.2f of %.2f km\n", dry.carved[0].end_relief_km,
                     dry.carved[0].fresh_depth_km);
        CHECK(dry.carved[0].end_relief_km > 0.85 * dry.carved[0].fresh_depth_km);   // 0.90 to 0.94 by the spot; rain leaves 0.59 to 0.82
    }

    // held_key_impacts: the history holds the big craters, so it re-runs for another age.
    rock::History held;
    rock::bake_rocky(device, twin(worlds, "earth", {{"body.age_gyr", 4.5}}), n, nullptr, false, &held);
    const BakedWorld via = rock::bake_rocky(device, twin(worlds, "earth", {{"body.age_gyr", 2.0}}), n, nullptr, false, &held);
    const BakedWorld own = rock::bake_rocky(device, twin(worlds, "earth", {{"body.age_gyr", 2.0}}), n);
    double worst = 0;
    for (std::size_t t = 0; t < own.height.size() / 4; t++)
        worst = std::max(worst, double(std::abs(own.height[t * 4] - via.height[t * 4])));
    std::fprintf(stderr, "held_key_impacts: at 2 Gyr through a 4.5 Gyr held history, %.3f m from its own\n", worst);
    CHECK(worst < 1e-3);

    // held_carves_by_id: a held history over a sweep of the air keeps its
    // carves (thick air removes only smaller craters, shifting the record);
    // its carved basins are found by their craters' ids, not their places in
    // the record, so the same ones survive.
    const std::map<std::string, double> wet_mars = {
        {"star.insolation", 0.95}, {"composition.atmosphere_bar", 1.0}, {"composition.water", 0.5},
        {"composition.ice", 0}};   // held: the crust's ice would follow the star otherwise
    std::map<std::string, double> thick = wet_mars;
    thick["composition.atmosphere_bar"] = 60;
    thick["star.insolation"] = 0.15;   // wet and ice-free under it (~358 K), as the held history was
    rock::History mh;
    rock::RockyStats thin_s, thick_s;
    rock::bake_rocky(device, twin(worlds, "mars", wet_mars), 128, &thin_s, false, &mh);
    rock::bake_rocky(device, twin(worlds, "mars", thick), 128, &thick_s, false, &mh);
    std::fprintf(stderr, "held_carves_by_id: carved basins alive, 1 bar %d, 60 bar through the held history %d; "
                         "record %d then %d\n", thin_s.carved_alive, thick_s.carved_alive, thin_s.record_size,
                 thick_s.record_size);
    CHECK(thin_s.record_size != thick_s.record_size);   // the air did shift the record
    CHECK(thin_s.carved_alive > 0 && thick_s.carved_alive == thin_s.carved_alive);
}

// The mean rim-to-floor relief (m) of craters given as (x, y, z, radius km)
// in a baked height map: rim 0.9-1.1 radii, floor inside 0.3.
double mean_relief_m(const BakedWorld &w, const std::vector<double> &craters, double R)
{
    const int n = w.size;
    std::vector<Vec3> dirs;
    dirs.reserve(std::size_t(6 * n * n));
    for (int f = 0; f < 6; f++)
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++)
                dirs.push_back(cube_texel_direction(f, i, j, n));
    double sum = 0;
    int count = 0;
    for (std::size_t k = 0; k + 3 < craters.size(); k += 4) {
        const Vec3 c{craters[k], craters[k + 1], craters[k + 2]};
        const double r = craters[k + 3] / R;
        double rim = 0, rn = 0, fl = 0, fn = 0;
        for (std::size_t t = 0; t < dirs.size(); t++) {
            const double x = arc(dirs[t], c) / r;
            if (x < 0.3)
                fl += w.height[t * 4], fn++;
            else if (x > 0.9 && x < 1.1)
                rim += w.height[t * 4], rn++;
        }
        if (fn > 0 && rn > 0)
            sum += rim / rn - fl / fn, count++;
    }
    return count ? sum / count : 0;
}

// Wear by place and rock (Task 4): wet ground wears craters faster than dry,
// hard old crust keeps them better than soft beds, and an icy crust relaxes
// its old craters toward palimpsests.
void wear_tests(Device &device, const std::string &worlds)
{
    rock::RockyStats wet, dry;
    rock::bake_rocky(device, twin(worlds, "earth"), 128, &wet);
    rock::bake_rocky(device, twin(worlds, "earth", {{"rock.erosion", 0}}), 128, &dry);
    // (On basement against on beds is printed, not checked: it compares places
    // -- eroding uplands, sinking basins -- more than rocks, and Earth's known
    // craters lie mostly in sedimentary targets. Hardness reaches wear through
    // the history's erosion, which goes by the rock.)
    std::fprintf(stderr, "wet_wears: mean wear over 20 km, wet %.3f, dry %.3f; on basement %.3f, on beds %.3f\n",
                 wet.mean_wear, dry.mean_wear, wet.wear_hard, wet.wear_soft);
    CHECK(wet.mean_wear > dry.mean_wear + 0.3);

    rock::RockyStats icy, rocky_;
    const BakedWorld ice = rock::bake_rocky(device, twin(worlds, "callisto"), 512, &icy);
    const BakedWorld rock_ = rock::bake_rocky(device, twin(worlds, "callisto", {{"rock.ice", 0}}), 512, &rocky_);
    // Relaxation goes by size (Schenk 2002: Ganymede's and Callisto's craters
    // shallow past ~30-60 km; palimpsests are the big old ones): the large
    // relax, the small keep their shape.
    auto sized = [](const std::vector<double> &c, double dmin, double dmax) {
        std::vector<double> out;
        for (std::size_t k = 0; k + 3 < c.size(); k += 4)
            if (2 * c[k + 3] >= dmin && 2 * c[k + 3] < dmax)
                out.insert(out.end(), c.begin() + long(k), c.begin() + long(k) + 4);
        return out;
    };
    const double R = 2410.0;
    const auto big_i = sized(icy.drawn_old, 120, 1e9), big_r = sized(rocky_.drawn_old, 120, 1e9);
    const auto small_i = sized(icy.drawn_old, 0, 60), small_r = sized(rocky_.drawn_old, 0, 60);
    const double bi = mean_relief_m(ice, big_i, R), br = mean_relief_m(rock_, big_r, R);
    const double si = mean_relief_m(ice, small_i, R), sr = mean_relief_m(rock_, small_r, R);
    std::fprintf(stderr, "ice_relaxes: old craters' relief, over 120 km icy %.0f m (%zu), rocky %.0f m (%zu); "
                         "under 60 km icy %.0f m (%zu), rocky %.0f m (%zu)\n",
                 bi, big_i.size() / 4, br, big_r.size() / 4, si, small_i.size() / 4, sr, small_r.size() / 4);
    CHECK(big_i.size() >= 10 && bi < 0.6 * br);
    CHECK(small_i.size() >= 40 && si > 0.75 * sr);
}

// Crater lakes (Task 5): a closed crater holds water to its spill point
// where its band's rain exceeds open water's evaporation; none on an airless,
// dry world, and fewer on a hotter one. On a wet Mars (Earth's air, water and
// sun): Earth's own craters are mostly too small to hold a lake a texel wide.
void lake_tests(Device &device, const std::string &worlds)
{
    // lake_within_rim: a crater inside a higher ring (an older basin's wall)
    // holds its own lake, up to its rim, not the ring's.
    {
        const int ln = 64;
        const double LR = 1000, r = 200;
        const Vec3 c{1, 0, 0};
        std::vector<float> h(std::size_t(6) * ln * ln);
        for (int f = 0, t = 0; f < 6; f++)
            for (int j = 0; j < ln; j++)
                for (int i = 0; i < ln; i++, t++) {
                    const Vec3 d = cube_texel_direction(f, i, j, ln);
                    const double x = std::acos(std::clamp(d.x, -1.0, 1.0)) * LR / r;   // radii from the centre
                    h[std::size_t(t)] = float(x < 0.8 ? -1.0 : x < 1.1 ? 0.2 : x < 1.2 ? 0.0 : x < 1.45 ? 1.0 : 0.0);
                }
        const std::vector<float> lake = rock::detail::crater_lake(h, ln, LR, c, r, -10);
        double top = -1e9;
        int wet = 0;
        for (float l : lake)
            if (l > -1e29f)
                top = std::max(top, double(l)), wet++;
        std::fprintf(stderr, "lake_within_rim: %d texels, surface %.3f km (rim 0.2, ring 1.0)\n", wet, top);
        CHECK(wet > 0);
        CHECK(top <= 0.2 + 1e-4);
    }
    const std::map<std::string, double> wet_mars = {
        {"star.insolation", 0.95}, {"composition.atmosphere_bar", 1.0}, {"composition.water", 0.5},
        {"composition.ice", 0}};   // held: the crust's ice would follow the star otherwise
    std::map<std::string, double> hot_mars = wet_mars;
    hot_mars["star.insolation"] = 1.4;
    rock::RockyStats wet, hot, moon;
    rock::bake_rocky(device, twin(worlds, "mars", wet_mars), 256, &wet);
    rock::bake_rocky(device, twin(worlds, "mars", hot_mars), 256, &hot);
    rock::bake_rocky(device, twin(worlds, "moon"), 256, &moon);
    std::fprintf(stderr, "crater_lakes_wet_only: lake share wet mars %.2e (%d lakes, %d of %d texels in dry bands), "
                         "hot %.2e (%d, %d of %d), moon %.2e\n",
                 wet.lake_share, wet.lakes, wet.lake_dry_texels, wet.lake_texels, hot.lake_share, hot.lakes,
                 hot.lake_dry_texels, hot.lake_texels,
                 moon.lake_share);
    CHECK(wet.lakes > 0 && wet.lake_share > 0);
    // A lake's water balance is its crater's (by its centre's band); a wide
    // lake may reach over a band's edge, no further.
    CHECK(wet.lake_dry_texels <= 0.2 * wet.lake_texels && hot.lake_dry_texels <= 0.2 * hot.lake_texels);
    // Heat dries bands, so fewer craters hold a lake. Their number, not their
    // area: that hangs on which few wide craters the wet bands happen to cover.
    CHECK(hot.lakes < wet.lakes);
    CHECK(moon.lakes == 0 && moon.lake_share == 0);
}

double cloud_cover(const BakedWorld &w)
{
    double c = 0;
    for (std::size_t t = 0; t < w.clouds.size() / 4; t++)
        c += w.clouds[t * 4 + 3];
    return w.clouds.empty() ? 0 : c / double(w.clouds.size() / 4);
}

// Clouds and storms from the climate (Task 5): tropical cyclones only over
// warm sea, in the tropics, at real sizes; cloud that follows the rain.
void storm_tests(Device &device, const std::string &worlds)
{
    rock::RockyStats se, sc, sh, sb;
    const BakedWorld earth = rock::bake_rocky(device, earth_at(worlds, 1.0), 128, &se),
                     cold = rock::bake_rocky(device, earth_at(worlds, 0.9), 128, &sc),
                     hot = rock::bake_rocky(device, earth_at(worlds, 1.3), 128, &sh);
    rock::bake_rocky(device, earth_at(worlds, 1.0), 512, &sb);
    std::fprintf(stderr, "storms: cyclones Earth %d (eye %.0f km), cold %d, hot %d, Earth at 512 eye %.0f km; "
                         "cloud cover cold %.3f, Earth %.3f, hot %.3f\n",
                 se.cyclones, se.cyclone_eye_km, sc.cyclones, sh.cyclones, sb.cyclone_eye_km, cloud_cover(cold),
                 cloud_cover(earth), cloud_cover(hot));
    // storms_warm_only
    CHECK(se.cyclones >= 1 && sc.cyclones == 0);
    // storms_latitude
    bool tropical = !se.cyclone_lat.empty();
    for (double lat : se.cyclone_lat)
        tropical = tropical && std::abs(lat) >= 5 && std::abs(lat) <= 20;
    CHECK(tropical);
    // storms_size
    CHECK(se.cyclone_eye_km >= 15 && se.cyclone_eye_km <= 30);
    CHECK(sb.cyclone_eye_km >= 15 && sb.cyclone_eye_km <= 30);
    // clouds_follow_rain
    CHECK(cloud_cover(cold) < cloud_cover(earth) && cloud_cover(earth) < cloud_cover(hot));
}

// A tropical cyclone's cloud, at a size too coarse for its bands and at one that shows them.
void cyclone_tests(Device &device, const std::string &worlds)
{
    // cyclones_stay_put: a world's storms are in the same places, as big, at any size. A coast
    // may move by a texel and take one storm or add one, so all but one of them.
    std::vector<rock::RockyStats> sizes(3);
    for (int k = 0; k < 2; k++)
        rock::bake_rocky(device, earth_at(worlds, 1.0), 128 << k, &sizes[std::size_t(k)]);
    const auto shared = [](const rock::RockyStats &a, const rock::RockyStats &b) {
        int same = 0;
        for (std::size_t i = 0; i < a.cyclone_at.size(); i++)
            for (std::size_t j = 0; j < b.cyclone_at.size(); j++)
                same += std::hypot(a.cyclone_at[i].x - b.cyclone_at[j].x, a.cyclone_at[i].y - b.cyclone_at[j].y, a.cyclone_at[i].z - b.cyclone_at[j].z) < 1e-6 && std::abs(a.cyclone_radius[i] - b.cyclone_radius[j]) < 1e-6;
        return same;
    };
    const auto stay = [&](const char *what, const rock::RockyStats &a, const rock::RockyStats &b) {
        const int most = std::max(a.cyclones, b.cyclones), same = shared(a, b);
        std::fprintf(stderr, "cyclones: %s, %d and %d storms, %d the same\n", what, a.cyclones, b.cyclones, same);
        CHECK(same >= 1 && same >= most - 1);
    };
    stay("at 128 and 256", sizes[0], sizes[1]);
    for (int n : {512, 1024}) {
        rock::RockyStats &st = n == 512 ? sizes[2] : sizes[0];
        const rock::RockyStats before = n == 512 ? sizes[1] : sizes[2];
        st = {};
        const BakedWorld b = rock::bake_rocky(device, earth_at(worlds, 1.0), n, &st);
        stay(n == 512 ? "at 256 and 512" : "at 512 and 1024", before, st);
        const auto turned = [](double far) {   // as rock_clouds.comp's unwound()
            const double x = std::max(far / 0.25, 0.05);
            return 6.9 * 2 / (1 + x * x) * std::exp(-x * x / 60);
        };
        double with = 0, against = 0, core = 1;
        for (std::size_t k = 0; k < st.cyclone_at.size(); k++) {
            const Vec3 c = st.cyclone_at[k];
            const double level = std::hypot(c.x, c.z), way = c.y >= 0 ? 1 : -1;
            const Vec3 east{c.z / level, 0, -c.x / level};
            const Vec3 north{c.y * east.z - c.z * east.y, c.z * east.x - c.x * east.z, c.x * east.y - c.y * east.x};
            const auto cover = [&](double far, double angle) {   // `far` in the storm's radii
                const double a = std::tan(far * st.cyclone_radius[k]), x = a * std::cos(angle), y = a * std::sin(angle);
                const FacePoint p = cube_face_point(
                    Vec3{c.x + x * east.x + y * north.x, c.y + x * east.y + y * north.y, c.z + x * east.z + y * north.z});
                const int i = std::clamp(int((p.a * 0.5 + 0.5) * n), 0, n - 1), j = std::clamp(int((p.b * 0.5 + 0.5) * n), 0, n - 1);
                return double(b.clouds[((std::size_t(p.face) * std::size_t(n) + std::size_t(j)) * std::size_t(n) + std::size_t(i)) * 4 + 3]);
            };
            double own = 0;
            for (int s = 0; s < 240; s++)
                own += cover(0.15, s * M_PI / 120) / 240;
            core = std::min(core, own);
            for (double far = 0.4; far < 0.8; far += 0.02)
                for (int s = 0; s < 240; s++) {
                    const double angle = s * M_PI / 120, turn = way * (turned(far + 0.12) - turned(far)), here = cover(far, angle);
                    with += std::pow(here - cover(far + 0.12, angle + turn), 2);
                    against += std::pow(here - cover(far + 0.12, angle - turn), 2);
                }
        }
        std::fprintf(stderr, "cyclones: at %d, %zu, the core %.2f covered; cloud differs %.2f times as much against their winding as along it\n",
                     n, st.cyclone_at.size(), core, against / with);
        CHECK(!st.cyclone_at.empty());
        // cyclones_have_cores: at any size. (0.40 at 512 when bands finer than the map speckled it.)
        CHECK(core > 0.55);
        // cyclones_wind_up: the showers lie along the way the storm's own wind has carried them round,
        // anticlockwise in the north and clockwise in the south, and not along that way's mirror
        // image. The bands are some 25 to 50 km apart: at 512 (20 km a texel) no map can show them.
        if (n >= 1024)
            CHECK(against > 1.3 * with);
    }
}

// Lid basements (stage 3b): a lid world runs the history, dry or not.
void lid_tests(Device &device, const std::string &worlds)
{
    // lid_history_runs
    for (const char *name : {"mars", "mercury", "earth"}) {
        rock::RockyStats st;
        rock::bake_rocky(device, twin(worlds, name), 128, &st);
        std::fprintf(stderr, "lid_history_runs: %s history %d\n", name, int(st.history_ran));
        CHECK(st.history_ran);
    }
    // repaved_uncratered: a moon whose tides repave it in thousands of years keeps no crater,
    // on its old continents either (Io has none); the same moon left to cool keeps them.
    for (bool heated : {true, false}) {
        rock::RockyStats st;
        const World w = parse_world("look = 1\nseed = 920042\n[body]\nradius_km = 2446\ngravity = 2.265\nage_gyr = 1.694\ntidal_heating = " +
                                        std::string(heated ? "1.2" : "0") + "\n[star]\nspectral_type = \"M2\"\ninsolation = 0.0162\n"
                                        "[composition]\natmosphere_bar = 0\ncrust_iron = 24.2\n", "moon");
        rock::bake_rocky(device, rocky_description(w), 128, &st);
        std::fprintf(stderr, "repaved_uncratered: %s, surface %.3g Gyr, %d craters over 20 km carved, %d drawn\n",
                     heated ? "heated by tides" : "left to cool", st.surface_age_gyr, st.carved_alive, st.craters_20km);
        CHECK(heated ? st.carved_alive + st.craters_20km == 0 : st.carved_alive + st.craters_20km > 10);
    }
    // venus_tessera: an overturned lid's old crust stands above plains of nearly one age.
    rock::RockyStats v;
    rock::bake_rocky(device, twin(worlds, "venus"), 128, &v);
    std::fprintf(stderr, "venus_tessera: old unflooded share %.3f, plains' ages over %.2f Gyr\n", v.tessera_share,
                 v.plains_age_spread_gyr);
    CHECK(v.tessera_share >= 0.05 && v.tessera_share <= 0.15);
    CHECK(v.plains_age_spread_gyr < 0.3);

    // fractures_same_at_sizes: the record is the history's, the same at every size.
    rock::RockyStats m128, m256;
    rock::bake_rocky(device, twin(worlds, "mars"), 128, &m128);
    rock::bake_rocky(device, twin(worlds, "mars"), 256, &m256);
    std::fprintf(stderr, "fractures_same_at_sizes: %d and %d drawn, hashes %llx %llx, %d vents\n", m128.fractures,
                 m256.fractures, (unsigned long long)m128.fracture_hash, (unsigned long long)m256.fracture_hash, m128.vents);
    CHECK(m128.fractures > 0 && m128.fracture_hash == m256.fracture_hash);
    CHECK(m128.vents > 0);

    // craters_around_fractures: craters older than a fracture batch are drawn before it, younger after.
    rock::RockyStats me;
    rock::bake_rocky(device, twin(worlds, "mercury"), 256, &me);
    const double wrong = double(me.fracture_order_violations) / std::max(me.fracture_pairs, 1);
    std::fprintf(stderr, "craters_around_fractures: Mercury %d fractures, %d of %d craters over them out of order (%.3f)\n",
                 me.fractures, me.fracture_order_violations, me.fracture_pairs, wrong);
    CHECK(me.fractures > 20 && me.fracture_pairs > 100 && wrong < 0.005);

    // fracture_under_lava: a graben older than the flood is buried where the lava is.
    {
        rock::RockyDescription plain = twin(worlds, "moon"), cut = plain;
        rock::Fracture f;
        f.kind = rock::Fracture::Kind::Graben;
        f.width_km = 20, f.throw_km = 1, f.age_myr = 4200;
        for (int k = 0; k <= 400; k++) {   // a great circle
            const double a = 2 * M_PI * k / 400;
            f.path.push_back({std::cos(a), 0, std::sin(a)});
        }
        cut.test_fractures.push_back(f);
        rock::RockyStats ps, cs;
        const BakedWorld a = rock::bake_rocky(device, plain, 128, &ps), b = rock::bake_rocky(device, cut, 128, &cs);
        // The flood's level is a share of the world's heights, so the graben
        // moves it a little everywhere; under the lava its trace is gone.
        std::vector<float> lava_change;
        double off_lava = 0;
        for (std::size_t t = 0; t < ps.flooded.size(); t++) {
            const double d = double(a.height[t * 4]) - b.height[t * 4];
            if (ps.flooded[t])
                lava_change.push_back(float(d));
            else
                off_lava = std::max(off_lava, std::abs(d));
        }
        std::sort(lava_change.begin(), lava_change.end());
        const double mid = lava_change.empty() ? 0 : lava_change[lava_change.size() / 2];
        double on_lava = 0;
        for (float d : lava_change)
            on_lava = std::max(on_lava, std::abs(d - mid));
        std::fprintf(stderr, "fracture_under_lava: trace on lava %.1f m (level moved %.1f m), off it %.1f m (%zu lava texels)\n",
                     on_lava, mid, off_lava, lava_change.size());
        CHECK(!lava_change.empty() && on_lava < 50 && off_lava > 300);
    }

    // held_key_lid: a held history re-runs when a lid key changes.
    {
        rock::History held;
        rock::RockyStats a, b;
        rock::bake_rocky(device, twin(worlds, "mercury"), 128, &a, false, &held);
        rock::bake_rocky(device, twin(worlds, "mercury", {{"rock.contraction", 2.0}}), 128, &b, false, &held);
        std::fprintf(stderr, "held_key_lid: hashes %llx then %llx\n", (unsigned long long)a.fracture_hash,
                     (unsigned long long)b.fracture_hash);
        CHECK(a.fracture_hash != b.fracture_hash);
    }

    // no_stamps: a plate world given shields has no plumes and no stamped cones.
    {
        const BakedWorld e = rock::bake_rocky(device, twin(worlds, "earth"), 128),
                         s = rock::bake_rocky(device, twin(worlds, "earth", {{"rock.shields", 5.0}, {"rock.rift", 1.0}}), 128);
        double worst = 0;
        for (std::size_t t = 0; t < e.height.size() / 4; t++)
            worst = std::max(worst, double(std::abs(e.height[t * 4] - s.height[t * 4])));
        std::fprintf(stderr, "no_stamps: Earth with shields and rift differs by %.4f km\n", worst);
        CHECK(worst < 1e-4);
    }
}

// `alone`: the climate's own checks, without the other parts.
void climate_tests(Device &device, const std::string &worlds, const BakedWorld &moon96, bool alone = false)
{
    if (!alone) {
        lid_tests(device, worlds);
        longitude_tests(device, worlds);
        held_history_tests(device, worlds);
        review_fix_tests(device, worlds);
        impacts_tests(device, worlds);
        carve_tests(device, worlds);
        wear_tests(device, worlds);
        lake_tests(device, worlds);
        storm_tests(device, worlds);
        life_tests(device, worlds);
    }
    const uint64_t h = fnv(moon96.normal, fnv(moon96.height, fnv(moon96.albedo)));
    std::fprintf(stderr, "climate_off_unchanged: hash %016llx\n", (unsigned long long)h);
    CHECK(h == CLIMATE_OFF_GOLDEN);

    const int n = 128;
    rock::RockyStats sc, se, sh;
    const BakedWorld cold = rock::bake_rocky(device, earth_at(worlds, 0.8), n, &sc),
                     earth = rock::bake_rocky(device, earth_at(worlds, 1.0), n, &se),
                     hot = rock::bake_rocky(device, earth_at(worlds, 1.3), n, &sh);
    for (auto [name, st] : {std::pair{"0.8", &sc}, {"1.0", &se}, {"1.3", &sh}})
        std::fprintf(stderr,
                     "climate: Earth at %s: mean %.1f K, ice %.3f, land ice %.3f km, sea %.3f km, desert %.3f, plants %.3f\n",
                     name, st->climate_mean_k, st->ice_share, st->land_ice_km, st->sea_level_km, st->desert_share,
                     st->plant_share);
    // climate_earth
    CHECK_NEAR(se.climate_mean_k, 288, 4);
    CHECK(se.land_ice_km < 0.12);
    CHECK(se.ice_share > 0.03 && se.ice_share < 0.2);
    // climate_cold_hot
    CHECK(sc.ice_share > se.ice_share && se.ice_share > sh.ice_share);
    CHECK(sc.sea_level_km < se.sea_level_km && se.sea_level_km < sh.sea_level_km);
    CHECK(sc.desert_share < sh.desert_share && se.desert_share < sh.desert_share);
    CHECK(std::abs(ice_area(earth, n) - se.ice_share) < 0.01);   // the stat is the masks'
    (void)cold;
    (void)hot;
    // climate_sideways
    rock::RockyStats ss;
    const BakedWorld side = rock::bake_rocky(device, earth_at(worlds, 1.0, 98), n, &ss);
    std::fprintf(stderr, "climate: tilt 98: ice %.3f (Earth %.3f), within 15 deg %.3f (Earth %.3f)\n", ss.ice_share,
                 se.ice_share, ice_area(side, n, 15), ice_area(earth, n, 15));
    CHECK(std::abs(ss.ice_share - se.ice_share) > 0.02);
    CHECK(ice_area(side, n, 15) > ice_area(earth, n, 15));
    // climate_any_size
    rock::RockyStats s96, s192;
    rock::bake_rocky(device, earth_at(worlds, 1.0), 96, &s96);
    rock::bake_rocky(device, earth_at(worlds, 1.0), 192, &s192);
    CHECK(std::abs(s96.ice_share - s192.ice_share) < 0.02);
    CHECK(std::abs(s96.sea_level_km - s192.sea_level_km) < 0.02);
    // climate_edges
    for (auto [water, ins] : {std::pair{0.01, 1.0}, {3.7, 1.75}}) {
        rock::RockyDescription d = earth_at(worlds, ins);
        d.values["water_km"] = water;
        const BakedWorld e = rock::bake_rocky(device, d, 64);
        bool ok = true;
        for (const auto *v : {&e.albedo, &e.height, &e.normal, &e.clouds, &e.detail})
            for (float x : *v)
                ok = ok && std::isfinite(x);
        std::fprintf(stderr, "climate_edges: water %.2f, insolation %.2f: %s\n", water, ins, ok ? "finite" : "NOT FINITE");
        CHECK(ok);
    }
}

rock::RockyDescription moon()
{
    rock::RockyDescription d;
    d.seed = 3;
    d.values = {{"radius_km", 1737}, {"gravity", 1.62}, {"albedo", 0.12}, {"craters", 1}, {"largest_basin", 2500},
                {"volcanism", 0.17}, {"flood_time", 0.8}, {"mare_dark", 0.55}, {"rays", 0.03}, {"iron", 0.1}};
    return d;
}

// The interpolating cubic B-spline: coefficients c give back v at the knots.
void prefilter_interpolates()
{
    const int n = 64;
    std::vector<double> v(n), c(n);
    for (int k = 0; k < n; k++)
        v[std::size_t(k)] = c[std::size_t(k)] = std::sin(k * 0.7) + 0.3 * std::cos(k * 2.9) + (k % 5 == 0 ? 1 : 0);
    rock::detail::prefilter(c.data(), n, 1);
    double worst = 0;
    for (int k = 0; k < n; k++) {
        double at = (c[std::size_t((k + n - 1) % n)] + 4 * c[std::size_t(k)] + c[std::size_t((k + 1) % n)]) / 6;
        worst = std::max(worst, std::abs(at - v[std::size_t(k)]));
    }
    std::fprintf(stderr, "rocky: prefiltered spline at the knots, worst error %.2e\n", worst);
    CHECK(worst < 1e-9);
}

// Height averaged down to half the size.
std::vector<double> halve(const std::vector<float> &h, int n)
{
    int m = n / 2;
    std::vector<double> out(std::size_t(6) * m * m);
    for (int f = 0; f < 6; f++)
        for (int j = 0; j < m; j++)
            for (int i = 0; i < m; i++) {
                double s = 0;
                for (int b = 0; b < 2; b++)
                    for (int a = 0; a < 2; a++)
                        s += h[((std::size_t(f) * n + std::size_t(2 * j + b)) * n + std::size_t(2 * i + a)) * 4];
                out[(std::size_t(f) * m + std::size_t(j)) * m + std::size_t(i)] = s / 4;
            }
    return out;
}

double correlation(const std::vector<double> &a, const std::vector<double> &b)
{
    double ma = 0, mb = 0;
    for (std::size_t i = 0; i < a.size(); i++)
        ma += a[i], mb += b[i];
    ma /= double(a.size()), mb /= double(b.size());
    double sab = 0, saa = 0, sbb = 0;
    for (std::size_t i = 0; i < a.size(); i++)
        sab += (a[i] - ma) * (b[i] - mb), saa += (a[i] - ma) * (a[i] - ma), sbb += (b[i] - mb) * (b[i] - mb);
    return sab / std::sqrt(saa * sbb);
}

}   // namespace

// The level that holds a layer of water over a height map (the sea's, and
// an old sea's for evaporite flats).
void level_holding_holds()
{
    std::vector<float> flat(100, 0.0f);
    std::vector<double> area(100, 1.0);
    CHECK(std::abs(rock::detail::level_holding(flat, area, 0.3) - 0.3) < 1e-6);   // level_holding_flat
    std::vector<float> bowl(100, 0.0f);
    for (int i = 50; i < 100; i++)
        bowl[std::size_t(i)] = 10.0f;
    CHECK(std::abs(rock::detail::level_holding(bowl, area, 0.3) - 0.6) < 1e-6);   // level_holding_bowl
}

// What clear air sends back, shallow and deep.
void air_tests(Device &device)
{
    // deep_air_pales: clear nitrogen is blue while shallow and nearly white when deep, and brighter.
    auto sky = [&](double bar) {
        const BakedWorld w = bake_world(device, parse_world("look = 1\nseed = 3\n[body]\nradius_km = 6000\ngravity = 9\n"
            "[composition]\nwater = 0\natmosphere = \"n2\"\natmosphere_bar = " + std::to_string(bar) + "\n", "sky"), 32, BakeOptions{});
        return std::array<double, 3>{w.air->albedo[0], w.air->albedo[1], w.air->albedo[2]};
    };
    const auto shallow = sky(2), deeper = sky(45), deepest = sky(150);
    std::fprintf(stderr, "rocky: clear nitrogen's red over blue, %.2f under 2 bar, %.2f under 45, %.2f under 150\n", shallow[0] / shallow[2],
                 deeper[0] / deeper[2], deepest[0] / deepest[2]);
    CHECK(shallow[0] < 0.5 * shallow[2] && deeper[0] > 0.7 * deeper[2] && deepest[0] > 0.9 * deepest[2]);
    CHECK(deepest[1] > 0.85 && deepest[1] < 1 && shallow[1] < 0.7);
    // thin_air_is_faint: Earth's clear sky sends back ~7% of sunlight (Rayleigh's
    // albedo at a depth of 0.1), not a grey veil over the ground.
    {
        const BakedWorld w = bake_world(device, parse_world("look = 1\nseed = 3\n[body]\nradius_km = 6371\ngravity = 9.8\n"
            "[composition]\nwater = 0\natmosphere = \"n2\"\natmosphere_bar = 1\n", "sky"), 32, BakeOptions{});
        const float *a1 = w.air->albedo.data();
        const double back = w.air_cover * (0.2126 * a1[0] + 0.7152 * a1[1] + 0.0722 * a1[2]);
        std::fprintf(stderr, "rocky: Earth's clear air sends back %.3f of the light\n", back);
        CHECK(back > 0.05 && back < 0.085);
    }
}

int main(int argc, char **argv)
{
    prefilter_interpolates();
    level_holding_holds();

    std::unique_ptr<Device> device;
    try {
        device = Device::create_headless();
    } catch (const GpuError &e) {
        std::fprintf(stderr, "rocky: GPU part skipped, %s\n", e.what());
        return g_failures ? 1 : 77;
    }
    std::fprintf(stderr, "rocky: on %s (%s)\n", device->name().c_str(), device->driver().c_str());
    // Parts, which ctest runs apart (CMakeLists.txt): base is all that no other holds. None: everything.
    const std::string part = argc > 2 ? argv[2] : "";
    if (part == "wear") {
        wear_tests(*device, argv[1]);
        storm_tests(*device, argv[1]);
        return test_result("rocky wear");
    }
    if (part == "cyclones") {
        cyclone_tests(*device, argv[1]);
        return test_result("rocky cyclones");
    }
    if (part == "craters") {
        impacts_tests(*device, argv[1]);
        return test_result("rocky craters");
    }
    const bool only_climate = argc > 2 && std::string(argv[2]) == "climate";
    if (argc > 2 && std::string(argv[2]) == "impacts") {
        impacts_tests(*device, argv[1]);
        carve_tests(*device, argv[1]);
        wear_tests(*device, argv[1]);
        lake_tests(*device, argv[1]);
        return test_result("rocky impacts");
    }
    if (argc > 2 && std::string(argv[2]) == "lid") {   // the quick part, while working on it
        lid_tests(*device, argv[1]);
        return test_result("rocky lid");
    }
    if (argc > 2 && std::string(argv[2]) == "carves") {   // the quick part, while working on it
        carve_tests(*device, argv[1]);
        return test_result("rocky carves");
    }
    if (argc > 2 && std::string(argv[2]) == "air") {
        air_tests(*device);
        return test_result("rocky air");
    }
    if (argc > 2 && std::string(argv[2]) == "life") {   // the quick part, while working on it
        life_tests(*device, argv[1]);
        return test_result("rocky life");
    }
    if (argc > 2 && std::string(argv[2]) == "lakes") {   // the quick part, while working on it
        lake_tests(*device, argv[1]);
        return test_result("rocky lakes");
    }
    if (argc > 2 && std::string(argv[2]) == "longitude") {   // the quick part, while working on it
        longitude_tests(*device, argv[1]);
        held_history_tests(*device, argv[1]);
        review_fix_tests(*device, argv[1]);
        return test_result("rocky longitude");
    }

    // Levels against one crater a pass: bit for bit.
    const int size = 96;
    rock::RockyStats levelled, serial;
    BakedWorld a = rock::bake_rocky(*device, moon(), size, &levelled);
    if (only_climate || part == "model") {
        climate_tests(*device, argv[1], a, part == "model");
        return test_result("rocky climate");
    }
    rock::RockyDescription one = moon();
    one.serial = true;
    BakedWorld b = rock::bake_rocky(*device, one, size, &serial);
    std::fprintf(stderr, "rocky: %d craters in %d passes, or %d one by one\n", levelled.craters, levelled.levels,
                 serial.levels);
    CHECK(levelled.craters > 100 && levelled.levels < levelled.craters / 2);
    CHECK(a.height == b.height && a.albedo == b.albedo);

    // A bake repeats.
    BakedWorld again = rock::bake_rocky(*device, moon(), size);
    CHECK(again.height == a.height && again.albedo == a.albedo && again.normal == a.normal);

    const std::size_t texels = std::size_t(6) * size * size;
    // A small bake has the large one's terrain: the same basins and craters,
    // only without the smallest.
    BakedWorld big = rock::bake_rocky(*device, moon(), 2 * size);
    std::vector<double> small(texels);
    for (std::size_t t = 0; t < texels; t++)
        small[t] = a.height[t * 4];
    double r = correlation(halve(big.height, 2 * size), small);
    std::fprintf(stderr, "rocky: height at %d against %d, correlation %.3f\n", size, 2 * size, r);
    CHECK(r > 0.9);

    // Well formed: finite, unit normals, the albedo's mean is the world's.
    bool finite = true;
    double worst_normal = 0, mean = 0, area = 0;
    for (int f = 0, t = 0; f < 6; f++)
        for (int j = 0; j < size; j++)
            for (int i = 0; i < size; i++, t++) {
                const float *al = &a.albedo[std::size_t(t) * 4], *nm = &a.normal[std::size_t(t) * 4];
                for (int k = 0; k < 4; k++)
                    finite = finite && std::isfinite(al[k]) && std::isfinite(nm[k]) &&
                             std::isfinite(a.height[std::size_t(t) * 4]) && std::isfinite(a.orm[std::size_t(t) * 4]);
                worst_normal = std::max(worst_normal, std::abs(std::sqrt(nm[0] * nm[0] + nm[1] * nm[1] + nm[2] * nm[2]) - 1.0));
                double w = cube_texel_solid_angle(i, j, size);
                mean += w * (0.2126 * al[0] + 0.7152 * al[1] + 0.0722 * al[2]);
                area += w;
            }
    mean /= area;
    std::fprintf(stderr, "rocky: mean albedo %.4f (asked 0.12), heights %.1f to %.1f km\n", mean, a.height_min_m / 1000,
                 a.height_max_m / 1000);
    CHECK(finite);
    CHECK(worst_normal < 1e-4);
    CHECK(std::abs(mean - 0.12) < 0.006);
    CHECK(a.height_max_m - a.height_min_m > 2000 && a.height_max_m - a.height_min_m < 30000);

    // The late history and clouds: every feature on, at a small size; the
    // bake repeats, and the clouds come out.
    rock::RockyDescription all = moon();
    all.values.insert({{"shields", 3}, {"rift", 1}, {"valleys", 0.3}, {"paterae", 20}, {"lineae", 30}, {"chaos", 0.5},
                       {"sulfur", 0.5}, {"dust", 0.5}, {"rust", 0.5}, {"caps", 75}, {"clouds", 0.6}, {"dust_storms", 2},
                       {"nitrogen", 0.05}, {"tholins", 0.6}});
    BakedWorld l1 = rock::bake_rocky(*device, all, 64), l2 = rock::bake_rocky(*device, all, 64);
    CHECK(l1.height == l2.height && l1.albedo == l2.albedo && l1.clouds == l2.clouds);
    CHECK(l1.clouds.size() == std::size_t(6) * 64 * 64 * 4);
    double cover = 0;
    bool late_finite = true;
    for (std::size_t t = 0; t < l1.clouds.size() / 4; t++) {
        cover += l1.clouds[t * 4 + 3];
        late_finite = late_finite && std::isfinite(l1.clouds[t * 4 + 3]) && std::isfinite(l1.height[t * 4]) &&
                      std::isfinite(l1.albedo[t * 4]);
    }
    cover /= double(l1.clouds.size() / 4);
    std::fprintf(stderr, "rocky: every feature: heights %.1f to %.1f km, mean cloud cover %.3f\n", l1.height_min_m / 1000,
                 l1.height_max_m / 1000, cover);
    CHECK(late_finite);
    CHECK(cover > 0.01 && cover < 0.9);
    CHECK(l1.height_max_m > a.height_max_m);   // the shields stand above the Moon's highlands

    // Under a hazy atmosphere: the surface fades into a plain veil as the
    // pressure rises, smoothly, and the height stays the surface's. The
    // knobs the air would derive (dust, wear, valleys...) are pinned, so the
    // surface under the veil is the same at every pressure.
    auto at = [&](double bar, bool down = true) {
        std::string toml = "look = 1\nseed = 3\n[body]\nradius_km = 1737\ngravity = 1.62\nobliquity_deg = 0\n[rock]\ncraters = 1\n"
                           "degradation = 0.6\nrays = 0.05\nalbedo = 0.12\ndust = 0\nrust = 0\ncaps = 0\nclouds = 0\n"
                           "dust_storms = 0\nvalleys = 0\nsalt = 0\nerosion = 0\n"
                           "[composition]\nhaze = 0.2\natmosphere_bar = " + std::to_string(bar) + "\n";   // hazy: a veil, not a deck
        BakeOptions o;
        o.bake_down = down;
        return bake_world(*device, parse_world(toml, "veiled"), 32, o);
    };
    auto spread = [](const BakedWorld &w) {   // rms deviation of the albedo's green channel
        double m = 0, v = 0;
        std::size_t n = w.albedo.size() / 4;
        for (std::size_t t = 0; t < n; t++)
            m += w.albedo[t * 4 + 1];
        m /= double(n);
        for (std::size_t t = 0; t < n; t++)
            v += (w.albedo[t * 4 + 1] - m) * (w.albedo[t * 4 + 1] - m);
        return std::sqrt(v / double(n));
    };
    BakedWorld clear = at(0), thin = at(1), mid = at(4), thick = at(100);
    double s0 = spread(clear), s1 = spread(thin), s2 = spread(mid), s3 = spread(thick);
    std::fprintf(stderr, "rocky: albedo spread under 0, 1, 4, 100 bar: %.4f %.4f %.4f %.4f\n", s0, s1, s2, s3);
    CHECK(s0 > s1 && s1 > s2 && s2 > s3 && s3 < 1e-4);
    // haze_has_seasons: Titan's two halves, 15% apart in the blue near the equinox, change places by the next.
    auto halves = [&](double season, double tilt) {
        BakeOptions o;
        o.bake_down = true;
        const BakedWorld w = bake_world(*device, parse_world("look = 1\nseed = 3\n[body]\nradius_km = 2575\ngravity = 1.35\nyear_days = 10759\n"
            "obliquity_deg = " + std::to_string(tilt) + "\nseason = " + std::to_string(season) +
            "\n[composition]\nhaze = 1\natmosphere_bar = 100\n", "titan"), 32, o);
        double north = 0, south = 0;
        for (std::size_t t = 0; t < w.albedo.size() / 4; t++)
            (w.direction[t * 4 + 1] > 0 ? north : south) += w.albedo[t * 4 + 2];
        return north / south;
    };
    const double autumn = halves(0.25, 26.7), spring = halves(0.75, 26.7), untilted = halves(0.25, 0);
    std::fprintf(stderr, "rocky: hazy north over south in the blue, %.3f in autumn, %.3f in spring, %.3f untilted\n", autumn, spring, untilted);
    CHECK(autumn > 1.08 && autumn < 1.17 && spring > 0.86 && spring < 0.93 && std::abs(untilted - 1) < 1e-3);
    // Thin air leaves the ground as it is; thick air stops small impactors (impacts.hpp), by design.
    CHECK(thin.height == clear.height);
    // As layers: the surface is the ground alone, whatever the air's depth, the
    // air a layer over it that composes to the baked-down maps. Its colour is
    // the airless one's but for what bare space does: that one is redder.
    BakedWorld layered = at(4, false);
    CHECK(layered.air != nullptr && clear.air == nullptr);
    CHECK(layered.albedo == at(1, false).albedo && layered.height == clear.height);
    auto redness = [](const BakedWorld &w) {
        double r = 0, b = 0;
        for (std::size_t t = 0; t < w.albedo.size() / 4; t++)
            r += w.albedo[t * 4], b += w.albedo[t * 4 + 2];
        return r / b;
    };
    std::fprintf(stderr, "rocky: red over blue, airless %.3f, under air %.3f\n", redness(clear), redness(layered));
    CHECK(redness(clear) > 1.1 * redness(layered));
    double worst_compose = 0;
    if (layered.air) {
        const float c = float(layered.air_cover);
        for (std::size_t t = 0; t < mid.albedo.size(); t++)
            worst_compose = std::max(worst_compose, double(std::abs(
                mid.albedo[t] - ((1 - c) * layered.albedo[t] + c * layered.air->albedo[t]))));
        std::fprintf(stderr, "rocky: 4 bar as layers: air cover %.3f, composes to the baked-down albedo within %.1e\n",
                     layered.air_cover, worst_compose);
    }
    CHECK(worst_compose < 1e-5);
    // opaque_air_hides_lava: nothing of a molten ground gets out through hundreds of
    // bars of steam, though a renderer lets a millionth of it by (it was 0.04 of sunlight).
    {
        const BakedWorld molten = bake_world(*device, parse_world("look = 1\nseed = 10\n[body]\nradius_km = 7500\ndensity = 6\n"
            "tidally_locked = true\n[star]\ninsolation = 30\n[composition]\natmosphere_bar = 1\nwater = 3\n", "molten"), 32, BakeOptions{});
        float brightest = 0;
        for (float v : molten.emission)
            brightest = std::max(brightest, v);
        std::fprintf(stderr, "rocky: lava under steam, brightest %.3g, cover %.6f\n", brightest, molten.air_cover);
        CHECK(molten.air && molten.air_cover > 0.999999 && 1e-6 * brightest < 1e-3);
    }

    // Water and climate: an Earth-like world repeats, its sea covers about
    // what Earth's does, and the sea is flat (no height below its level).
    // A dry world is unchanged by the climate's code: water 0 keeps it off.
    rock::RockyDescription earth;
    earth.seed = 11;
    earth.values = {{"radius_km", 6371}, {"gravity", 9.81}, {"albedo", 0.15}, {"craters", 0.003},
                    {"largest_basin", 300}, {"volcanism", 0}, {"rays", 0}, {"roughness", 0.6},
                    {"iron", 0.3}, {"continents", 1}, {"water_km", 2.7}, {"insolation", 1}, {"atmosphere_bar", 1}};
    rock::RockyStats es;
    rock::History past;
    BakedWorld e1 = rock::bake_rocky(*device, earth, 96, &es, false, &past), e2 = rock::bake_rocky(*device, earth, 96);
    CHECK(e1.height == e2.height && e1.albedo == e2.albedo);
    std::fprintf(stderr, "rocky: earth-like at 96: sea level %.2f km, %.0f%% under water\n", es.sea_level_km,
                 100 * es.ocean_share);
    CHECK(es.ocean_share > 0.55 && es.ocean_share < 0.85);
    CHECK(std::abs(e1.height_min_m - es.sea_level_km * 1000) < 1.0);
    // (The deep sea's colour is test_look's deep_sea_opaque: light fades within ~200 m.)

    // The belts follow the day's length: a slow spinner's climate differs, and
    // on the same history its height does not. (Left to its own it would: the
    // spin moves the climate, so how far the sea falls in the ice ages.)
    rock::RockyDescription slow = earth;
    slow.values["rotation_h"] = 600;
    rock::RockyStats spun_st;
    BakedWorld spun = rock::bake_rocky(*device, slow, 96, &spun_st, false, &past);
    {
        // The terrain, not the sea's surface: land ice moves the sea (the climate model).
        const float top = float(std::max(spun_st.sea_level_km, es.sea_level_km) * 1000) + 1.0f;
        bool same = spun.height.size() == e1.height.size();
        for (std::size_t t = 0; same && t < e1.height.size(); t += 4)
            if (e1.height[t] > top || spun.height[t] > top)
                same = e1.height[t] == spun.height[t];
        CHECK(same && spun.albedo != e1.albedo);
    }
    // Erosion: repeatable, lowers the land overall (creep may lift a valley
    // floor a little), raises no peak, and cuts nothing below the sea. The
    // sediment it carries to the sea lifts the sea a little.
    rock::RockyDescription cut = earth;
    cut.values["erosion"] = 1;
    rock::RockyStats cs;
    BakedWorld c1 = rock::bake_rocky(*device, cut, 96, &cs), c2 = rock::bake_rocky(*device, cut, 96);
    CHECK(c1.height == c2.height && c1.albedo == c2.albedo);
    std::fprintf(stderr, "rocky: erosion moved the sea from %.3f to %.3f km\n", es.sea_level_km, cs.sea_level_km);
    CHECK(std::abs(cs.sea_level_km - es.sea_level_km) < 0.5);
    bool lowered = true;
    double removed = 0;
    for (std::size_t t = 0; t < c1.height.size(); t += 4) {
        lowered = lowered && c1.height[t] >= float(cs.sea_level_km * 1000) - 1.0f;
        removed += e1.height[t] - c1.height[t];
    }
    std::fprintf(stderr, "rocky: erosion lowered the land by %.1f m on average\n", removed / double(c1.height.size() / 4));
    CHECK(lowered && removed > 0 && c1.height_max_m <= e1.height_max_m);
    rock::RockyDescription dry = earth;
    dry.values["water_km"] = 0;
    rock::RockyStats ds;
    BakedWorld d1 = rock::bake_rocky(*device, dry, 96, &ds);
    CHECK(ds.ocean_share == 0);
    CHECK(d1.height_min_m < e1.height_min_m - 2000);   // the dry basins are open

    // earthlike_bakes: the Earth twin's history gives it a sea, continents
    // and rivers.
    if (argc > 1) {
        rock::RockyStats ts;
        rock::bake_rocky(*device, rocky_description(load_world(std::string(argv[1]) + "/twins/earth_twin.toml")), 64, &ts);
        std::fprintf(stderr, "rocky: Earth twin at 64: sea %.2f km, %.0f%% under water, strongest river %.2f\n",
                     ts.sea_level_km, 100 * ts.ocean_share, ts.river_max);
        CHECK(ts.ocean_share > 0.5 && ts.ocean_share < 0.85 && ts.river_max > 0.5);
    }

    // Seasons and tilt. Luminance by band of latitude (the albedo is scaled
    // to the same mean whatever the season, so compare shares).
    auto band = [](const BakedWorld &w, double lo, double hi) {
        double sum = 0, count = 0;
        for (int f = 0, t = 0; f < 6; f++)
            for (int j = 0; j < w.size; j++)
                for (int i = 0; i < w.size; i++, t++) {
                    double y = cube_texel_direction(f, i, j, w.size).y;
                    if (y < lo || y > hi)
                        continue;
                    const float *c = &w.albedo[std::size_t(t) * 4];
                    sum += 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2];
                    count += 1;
                }
        return sum / count;
    };
    auto north_over_south = [&](const BakedWorld &w) { return band(w, 0.5, 1.0) / band(w, -1.0, -0.5); };
    rock::RockyDescription summer = earth, winter = earth, equinox = earth;
    summer.values["season"] = 0, winter.values["season"] = 0.5, equinox.values["season"] = 0.25;
    BakedWorld su = rock::bake_rocky(*device, summer, 64), wi = rock::bake_rocky(*device, winter, 64),
               eq = rock::bake_rocky(*device, equinox, 64), year = rock::bake_rocky(*device, earth, 64);
    double r_su = north_over_south(su), r_wi = north_over_south(wi), r_eq = north_over_south(eq),
           r_mean = north_over_south(year);
    std::fprintf(stderr, "rocky: north over south brightness: northern summer %.3f, equinox %.3f, mean %.3f, winter %.3f\n",
                 r_su, r_eq, r_mean, r_wi);
    CHECK(r_su < r_eq && r_eq < r_wi);   // snow and sea ice in the winter hemisphere
    CHECK(std::abs(r_eq - r_mean) < 0.25 * (r_wi - r_su));   // the equinox is near the year's mean
    rock::RockyDescription upright = earth, tipped = earth;
    upright.values["obliquity_deg"] = 0, tipped.values["obliquity_deg"] = 90;
    BakedWorld up = rock::bake_rocky(*device, upright, 64), tip = rock::bake_rocky(*device, tipped, 64);
    double p_up = band(up, 0.9, 1.0) / band(up, -0.3, 0.3), p_tip = band(tip, 0.9, 1.0) / band(tip, -0.3, 0.3);
    std::fprintf(stderr, "rocky: polar over equatorial brightness: no tilt %.2f, 90 degrees %.2f\n", p_up, p_tip);
    CHECK(p_up > p_tip);   // a world on its side has warm poles: less ice

    // Dry world seasonal polar caps (Mars at 90 deg obliquity): one huge winter
    // cap, summer cap sublimated away, flipping cleanly half an orbit later.
    rock::RockyDescription mars90;
    mars90.seed = 4;
    mars90.values = {{"radius_km", 3390}, {"gravity", 3.71}, {"albedo", 0.25}, {"dust", 0.9}, {"rust", 1.0},
                     {"caps", 80.0}, {"insolation", 0.431}, {"atmosphere_bar", 0.006}, {"obliquity_deg", 90}};
    mars90.values["season"] = 0.0;   // northern summer -> south winter cap
    BakedWorld m_nsum = rock::bake_rocky(*device, mars90, 64);
    mars90.values["season"] = 0.5;   // northern winter -> north winter cap
    BakedWorld m_nwin = rock::bake_rocky(*device, mars90, 64);
    double r_msu = north_over_south(m_nsum), r_mwi = north_over_south(m_nwin);
    std::fprintf(stderr, "rocky: Mars 90 deg N/S brightness: N-summer %.3f, N-winter %.3f\n", r_msu, r_mwi);
    CHECK(r_msu < 0.7 && r_mwi > 1.4);
    // Weather follows the water: more cloud over the sea than over land.
    rock::RockyDescription cloudy = earth;
    cloudy.values["clouds"] = 0.6;
    rock::RockyStats cls;
    BakedWorld cl = rock::bake_rocky(*device, cloudy, 64, &cls);
    double over_sea = 0, n_sea = 0, over_land = 0, n_land = 0;
    for (std::size_t t = 0; t < cl.height.size() / 4; t++) {
        bool sea = cl.height[t * 4] <= float(cls.sea_level_km * 1000) + 1.0f;
        (sea ? over_sea : over_land) += cl.clouds[t * 4 + 3];
        (sea ? n_sea : n_land) += 1;
    }
    std::fprintf(stderr, "rocky: cloud cover over sea %.2f, over land %.2f\n", over_sea / n_sea, over_land / n_land);
    CHECK(over_sea / n_sea > over_land / n_land);

    // Tidally locked eyeball world: warm sub-stellar (+x) open ocean & cloud anvil,
    // cold frozen anti-stellar (-x) ice sheet (brighter albedo, thinner cloud).
    rock::RockyDescription locked = earth;
    locked.values["tidally_locked"] = 1.0;
    locked.values["insolation"] = 0.74;
    locked.values["clouds"] = 0.55;
    BakedWorld lk = rock::bake_rocky(*device, locked, 64);
    double day_lum = 0, night_lum = 0, day_cl = 0, night_cl = 0, n_day = 0, n_night = 0;
    for (int f = 0, t = 0; f < 6; f++)
        for (int j = 0; j < 64; j++)
            for (int i = 0; i < 64; i++, t++) {
                double x = cube_texel_direction(f, i, j, 64).x;
                const float *c = &lk.albedo[std::size_t(t) * 4];
                double lum = 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2];
                double clv = lk.clouds[std::size_t(t) * 4 + 3];
                if (x > 0.5)
                    day_lum += lum, day_cl += clv, n_day += 1;
                else if (x < -0.5)
                    night_lum += lum, night_cl += clv, n_night += 1;
            }
    std::fprintf(stderr, "rocky: tidally locked day/night lum %.3f/%.3f, cloud %.3f/%.3f\n",
                 day_lum / n_day, night_lum / n_night, day_cl / n_day, night_cl / n_night);
    CHECK(night_lum / n_night > day_lum / n_day * 1.4);
    CHECK(day_cl / n_day > night_cl / n_night * 1.5);

    // Star-driven vegetation pigments: an M-dwarf world shifts foliage from green
    // (G > R) to dark crimson/red-absorbing (R > G).
    rock::RockyDescription mdwarf = earth;
    mdwarf.values["star_temp_k"] = 3200.0;
    BakedWorld mg = rock::bake_rocky(*device, mdwarf, 64);
    double g_r = 0, g_g = 0, m_r = 0, m_g = 0, nv = 0;
    for (std::size_t t = 0; t < year.albedo.size() / 4; t++) {
        // Pick vegetated land texels (grass or forest detail weight > 0.4).
        double veg = year.detail[t * 4 + 3] + year.detail2[t * 4 + 0];
        if (veg < 0.4)
            continue;
        g_r += year.albedo[t * 4 + 0], g_g += year.albedo[t * 4 + 1];
        m_r += mg.albedo[t * 4 + 0], m_g += mg.albedo[t * 4 + 1];
        nv += 1;
    }
    std::fprintf(stderr, "rocky: vegetation R/G ratio: G-dwarf %.3f, M-dwarf %.3f\n", g_r / g_g, m_r / m_g);
    CHECK(nv > 100);
    CHECK(m_r / m_g > g_r / g_g * 1.4);

    // Heat: a cold world has no emission map; the same world at 2000x
    // Earth's sunlight is a lava world, glowing orange (red over blue) in
    // its cracks and pools, and its glow is finite.
    auto lit = [&](double insolation) {
        std::string toml = "look = 1\nseed = 3\n[body]\nradius_km = 1737\ngravity = 1.62\n[rock]\ncraters = 1\n"
                           "[star]\ninsolation = " + std::to_string(insolation) + "\n";
        return bake_world(*device, parse_world(toml, "lit"), 32);
    };
    BakedWorld cold = lit(1), lava = lit(2000);
    double red = 0, blue = 0;
    bool glow_finite = true;
    for (std::size_t t = 0; t < lava.emission.size(); t += 4) {
        red += lava.emission[t], blue += lava.emission[t + 2];
        glow_finite = glow_finite && std::isfinite(lava.emission[t]) && lava.emission[t] >= 0;
    }
    std::fprintf(stderr, "rocky: lava world glow: brightest %.2f, red over blue %.1f\n", lava.emission_max,
                 red / std::max(blue, 1e-9));
    CHECK(cold.emission.empty() && cold.emission_max == 0);
    CHECK(!lava.emission.empty() && glow_finite && lava.emission_max > 1 && red > 3 * blue);
    // Heat darkens the ground: rock.albedo is the unheated mean, so the
    // mean albedo falls as the world heats rather than being scaled back.
    auto mean_albedo = [](const BakedWorld &w) {
        double m = 0;
        for (std::size_t t = 0; t < w.albedo.size(); t += 4)
            m += w.albedo[t + 1];
        return m / double(w.albedo.size() / 4);
    };
    BakedWorld baked = lit(250);
    std::fprintf(stderr, "rocky: mean albedo at 1x, 250x, 2000x: %.3f %.3f %.3f\n", mean_albedo(cold),
                 mean_albedo(baked), mean_albedo(lava));
    // (By less than a bare crust's would: its old ground is pale with what
    // the melt gave off, and ash lies round its volcanoes.)
    CHECK(mean_albedo(baked) < 0.88 * mean_albedo(cold) && mean_albedo(lava) < 0.88 * mean_albedo(cold) &&
          mean_albedo(lava) > 0.02);

    // state_map: --state writes the rock state as a map, several kinds on an
    // Earth-like world; without it, nothing.
    {
        const std::string earthlike = "look = 1\nseed = 3\n[body]\nradius_km = 6371\ngravity = 9.81\n"
                                      "[composition]\nwater = 2.5\natmosphere_bar = 1\n[star]\ninsolation = 1\n";
        BakeOptions o;
        o.state = true;
        const BakedWorld with = bake_world(*device, parse_world(earthlike, "state"), 64, o);
        const BakedWorld without = bake_world(*device, parse_world(earthlike, "state"), 64);
        std::map<long, int> colours;
        for (std::size_t t = 0; t + 3 < with.state.size(); t += 4) {
            const float sum = std::max(with.state[t] + with.state[t + 1] + with.state[t + 2], 1e-6f);   // hue, not the age's darkening
            const long key = std::lround(with.state[t] / sum * 50) * 100 + std::lround(with.state[t + 1] / sum * 50);
            colours[key]++;
        }
        std::fprintf(stderr, "rocky: state map %zu values, %zu kinds of colour\n", with.state.size(), colours.size());
        CHECK(with.state.size() == with.albedo.size() && colours.size() >= 3 && without.state.empty());
    }

    // The size path: a rocky world past ~2.3 Earth radii is all envelope,
    // and looks and is shaped as the giant with the same keys; one under
    // ~1.5 is untouched by it.
    auto sized = [&](double radius_km, bool rock) {
        std::string toml = "look = 1\nseed = 5\n[body]\nradius_km = " + std::to_string(radius_km) +
                           "\ngravity = 9\n[star]\ninsolation = 0.05\n" + (rock ? "[rock]\ncraters = 1\n" : "");
        BakeOptions few;
        few.particles = 3000;   // the deck's detail does not matter here; its speed does
        few.warmup = 100;
        few.solver_res = 32;
        few.bake_down = true;   // the world as seen, air and all
        return bake_world(*device, parse_world(toml, "sized"), 32, few);
    };
    BakedWorld neptune_rock = sized(20000, true), neptune_gas = sized(20000, false);
    double worst_albedo = 0, worst_height = 0;
    for (std::size_t t = 0; t < neptune_gas.albedo.size(); t++)
        worst_albedo = std::max(worst_albedo, double(std::abs(neptune_rock.albedo[t] - neptune_gas.albedo[t])));
    for (std::size_t t = 0; t < neptune_gas.height.size(); t += 4)
        worst_height = std::max(worst_height, double(std::abs(neptune_rock.height[t] - neptune_gas.height[t])));
    std::fprintf(stderr, "rocky: all envelope against the giant: albedo %.2e, height %.2e m\n", worst_albedo,
                 worst_height);
    CHECK(worst_albedo < 1e-6 && worst_height < 1e-3);
    BakedWorld rocky_small = sized(6000, true);
    bool refused = false;
    try {
        BakeOptions odd;
        odd.solver_res = 100;   // not a power of two
        bake_world(*device, parse_world("look = 1\n[giant]\ntemperature = 70\n", "odd"), 16, odd);
    } catch (const std::invalid_argument &) {
        refused = true;
    }
    CHECK(refused);
    CHECK(rocky_small.note.find("seen through") == std::string::npos);

    if (part != "base")
        climate_tests(*device, argv[1], a);
    return test_result("rocky");
}
