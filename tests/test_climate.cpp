// The climate model (src/rock/climate.*): a seasonal energy-balance model by
// latitude. On the CPU, no GPU needed.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "check.hpp"
#include "core/cube.hpp"
#include "core/derive.hpp"
#include "rock/climate.hpp"
#include "rock/rocky.hpp"

using namespace ecumene;
using namespace ecumene::rock;

namespace {

ClimateInput earth()
{
    ClimateInput in;
    in.land.assign(CLIMATE_BANDS, 0.3);
    return in;
}

ClimateInput with_insolation(double s)
{
    ClimateInput in = earth();
    in.insolation = s;
    in.mean_k = mean_surface_k(s, in.atmosphere_bar);
    in.hadley_deg = hadley_edge_deg(in.rotation_h, s);
    return in;
}

// The mean of the bands whose |latitude| is in [lo, hi).
double band_mean(const std::vector<float> &v, double lo, double hi)
{
    double s = 0, w = 0;
    for (int b = 0; b < CLIMATE_BANDS; b++) {
        const double a = std::abs(band_lat_deg(b));
        if (a >= lo && a < hi) {
            const double c = std::cos(band_lat_deg(b) * M_PI / 180);
            s += c * v[std::size_t(b)];
            w += c;
        }
    }
    return s / w;
}

double eq_mean(const ClimateBands &c) { return band_mean(c.t_mean, 0, 10); }
double pole_mean(const ClimateBands &c) { return band_mean(c.t_mean, 80, 90); }

// The first northern band, going poleward, whose ice share passes 0.5.
double ice_edge_deg(const ClimateBands &c)
{
    for (int b = CLIMATE_BANDS / 2; b < CLIMATE_BANDS; b++)
        if (c.ice[std::size_t(b)] > 0.5)
            return band_lat_deg(b);
    return 90;
}

int band_at(double lat)
{
    for (int b = 0; b < CLIMATE_BANDS; b++)
        if (std::abs(band_lat_deg(b) - lat) <= 1.0 + 1e-9)
            return b;
    return CLIMATE_BANDS / 2;
}

double swing(const ClimateBands &c, double lat)
{
    const auto b = std::size_t(band_at(lat));
    return c.t_warm[b] - c.t_cold[b];
}

double ice_total(const ClimateBands &c) { return band_mean(c.ice, 0, 90.01); }

void earth_reference()
{
    const ClimateBands e = run_climate(earth());
    std::fprintf(stderr, "climate: Earth mean %.1f K, equator %.1f, poles %.1f, ice edge %.0f deg\n", e.global_mean_k,
                 eq_mean(e), pole_mean(e), ice_edge_deg(e));
    CHECK_NEAR(e.global_mean_k, 288, 4);
    CHECK(eq_mean(e) > 295 && eq_mean(e) < 305);
    CHECK(pole_mean(e) > 235 && pole_mean(e) < 265);
    CHECK(ice_edge_deg(e) > 55 && ice_edge_deg(e) < 90);   // a third of every latitude land, the pole too: a cap, if a small one
    CHECK(!e.snowball);
    CHECK(e.t_k.size() == std::size_t(CLIMATE_BANDS) * CLIMATE_STEPS);
}

// earth_measured: Earth's own land by latitude gives Earth's own temperatures.
// Tens of degrees from the south pole: the land's share (ETOPO 2022), then the
// year's, January's and July's mean at sea level, K (NCEP's 2 m air 1991-2020,
// NOAA PSL). The two southernmost are left out: "sea level" there is far under the ice.
void earth_measured()
{
    static const double REAL[18][4] = {
        {1.00, 249, 270, 237}, {0.74, 253, 271, 242}, {0.11, 266, 273, 258},
        {0.01, 276, 278, 275}, {0.03, 283, 285, 281}, {0.11, 290, 293, 287},
        {0.23, 295, 298, 292}, {0.22, 299, 300, 297}, {0.24, 300, 300, 299},
        {0.23, 300, 300, 300}, {0.26, 300, 298, 301}, {0.38, 298, 292, 302},
        {0.42, 292, 285, 300}, {0.51, 284, 274, 294}, {0.57, 277, 266, 289},
        {0.71, 270, 256, 286}, {0.30, 263, 250, 277}, {0.06, 257, 243, 274}};
    ClimateInput in = earth();
    for (int b = 0; b < CLIMATE_BANDS; b++)
        in.land[std::size_t(b)] = REAL[b / 5][0];
    const ClimateBands c = run_climate(in);
    double off[3] = {}, w = 0;
    for (int k = 2; k < 18; k++) {
        double here[3] = {};
        for (int b = 5 * k; b < 5 * k + 5; b++) {   // the year starts at March's equinox: January is 0.81 round it, July 0.31
            here[0] += c.t_mean[std::size_t(b)] / 5;
            here[1] += c.t_k[std::size_t(b) * CLIMATE_STEPS + 39] / 5;
            here[2] += c.t_k[std::size_t(b) * CLIMATE_STEPS + 15] / 5;
        }
        const double a = std::cos((-85 + 10 * k) * M_PI / 180);
        w += a;
        for (int j = 0; j < 3; j++)
            off[j] += a * (here[j] - REAL[k][j + 1]) * (here[j] - REAL[k][j + 1]);
    }
    for (double &o : off)
        o = std::sqrt(o / w);
    std::fprintf(stderr, "climate: real Earth off by %.1f K over the year, January %.1f, July %.1f; ice at 75 S %.2f, 45 N %.2f, 85 N %.2f\n",
                 off[0], off[1], off[2], c.ice[std::size_t(band_at(-75))], c.ice[std::size_t(band_at(45))], c.ice[std::size_t(band_at(85))]);
    CHECK(off[0] < 2.5 && off[1] < 2.5 && off[2] < 3);   // 6.1, 6.5 and 5.6 before 2026-12-26
    CHECK(c.ice[std::size_t(band_at(-75))] > 0.5 && c.ice[std::size_t(band_at(85))] > 0.5);   // both caps last
    CHECK(c.ice[std::size_t(band_at(45))] < 0.1);
    const double icy_sea = c.ice[std::size_t(band_at(-67))], open_sea = c.ice[std::size_t(band_at(-55))];   // measured: 0.6 and under 0.05
    std::fprintf(stderr, "climate: ice at 67 S %.2f, 55 S %.2f\n", icy_sea, open_sea);
    CHECK(icy_sea > 0.25 && open_sea < 0.1);
}

void land_swings_more()
{
    // Over 30 to 60 N: one 2-degree band is below the model's reach (its
    // neighbours' diffusion holds it).
    ClimateInput a = earth(), b = earth();
    for (int k = band_at(31); k <= band_at(59); k++) {
        a.land[std::size_t(k)] = 0.9;
        b.land[std::size_t(k)] = 0.1;
    }
    const double sa = swing(run_climate(a), 45), sb = swing(run_climate(b), 45);
    std::fprintf(stderr, "climate: swing at 45N, land 0.9 %.1f K, land 0.1 %.1f K\n", sa, sb);
    CHECK(sa > 1.5 * sb);
}

void cooler_more_ice()
{
    const ClimateBands c = run_climate(with_insolation(0.9)), e = run_climate(with_insolation(1.0)),
                       w = run_climate(with_insolation(1.1));
    std::fprintf(stderr, "climate: ice 0.9 %.3f, 1.0 %.3f, 1.1 %.3f\n", ice_total(c), ice_total(e), ice_total(w));
    CHECK(ice_total(c) > ice_total(e) && ice_total(e) > ice_total(w));
    CHECK(c.global_mean_k < e.global_mean_k && e.global_mean_k < w.global_mean_k);
}

void snowball()
{
    const ClimateBands s = run_climate(with_insolation(0.75));
    CHECK(s.snowball);
    // A hot world keeps only winter snow on polar land: no band icy most of the year.
    const ClimateBands h = run_climate(with_insolation(1.3));
    CHECK(*std::max_element(h.ice.begin(), h.ice.end()) < 0.25f);
}

void sideways()
{
    ClimateInput in = earth();
    in.obliquity_deg = 98;
    const ClimateBands s = run_climate(in), e = run_climate(earth());
    std::fprintf(stderr, "climate: tilt 98, equator %.1f K, |lat|>80 %.1f K, swing at 60 %.1f K (Earth %.1f)\n",
                 eq_mean(s), pole_mean(s), swing(s, 60), swing(e, 60));
    CHECK(eq_mean(s) < pole_mean(s));
    CHECK(swing(s, 60) > 2.5 * swing(e, 60));
}

// retrograde_belt: a tilt past 90 swings the seasons as its supplement does,
// so the rain belt follows the sun as far as it would at 180 - tilt.
void retrograde_belt()
{
    for (double season : {0.0, 0.25, 0.5}) {
        const rock::Seasons a = rock::seasons(177, season, 30), b = rock::seasons(3, season, 30);
        std::fprintf(stderr, "retrograde_belt: season %.2f, shift %.2f at 177, %.2f at 3\n", season, a.shift, b.shift);
        CHECK(std::abs(a.shift - b.shift) < 1e-9);
    }
    CHECK(std::abs(rock::seasons(98, 0, 30).shift - rock::seasons(82, 0, 30).shift) < 1e-9);
}

void retrograde_same()
{
    ClimateInput a = earth(), b = earth();
    a.obliquity_deg = 177;
    b.obliquity_deg = 3;
    const ClimateBands ca = run_climate(a), cb = run_climate(b);
    double worst = 0;
    for (int k = 0; k < CLIMATE_BANDS; k++)
        worst = std::max(worst, double(std::abs(ca.t_mean[std::size_t(k)] - cb.t_mean[std::size_t(k)])));
    CHECK(worst < 0.5);
}

void thick_air_flat()
{
    ClimateInput in = earth();
    in.atmosphere_bar = 90;
    in.mean_k = mean_surface_k(in.insolation, 90);
    const ClimateBands c = run_climate(in);
    const auto [lo, hi] = std::minmax_element(c.t_mean.begin(), c.t_mean.end());
    std::fprintf(stderr, "climate: 90 bar, %.1f to %.1f K\n", *lo, *hi);
    CHECK(*hi - *lo < 8);
}

void thin_air_stable()
{
    ClimateInput in = earth();
    in.atmosphere_bar = 0.01;
    in.water_km = 1;
    in.mean_k = mean_surface_k(in.insolation, 0.01);
    const ClimateBands c = run_climate(in);
    bool ok = true;
    for (float t : c.t_k)
        ok = ok && std::isfinite(t) && t > 50 && t < 1000;
    CHECK(ok);
}

void slow_day_flatter()
{
    ClimateInput in = earth();
    in.rotation_h = 2000;
    in.hadley_deg = hadley_edge_deg(2000, 1);
    const ClimateBands s = run_climate(in), e = run_climate(earth());
    CHECK(eq_mean(s) - pole_mean(s) < eq_mean(e) - pole_mean(e));
}

double band_value(const std::vector<float> &v, double lat)
{
    // both hemispheres
    return 0.5 * (v[std::size_t(band_at(lat))] + v[std::size_t(band_at(-lat))]);
}

double global_rain(const ClimateBands &c) { return band_mean(c.rain, 0, 90.01); }

// The latitude of the least rain between 10 and 45 degrees (north).
double dry_belt_deg(const ClimateBands &c)
{
    double best = 1e9, at = 0;
    for (int b = 0; b < CLIMATE_BANDS; b++) {
        const double lat = band_lat_deg(b);
        if (lat >= 10 && lat <= 45 && c.rain[std::size_t(b)] < best) {
            best = c.rain[std::size_t(b)];
            at = lat;
        }
    }
    return at;
}

void rain_profile()
{
    const ClimateBands e = run_climate(earth());
    std::fprintf(stderr, "climate: Earth rain, equator %.2f, 25 deg %.2f, 50 deg %.2f\n", band_value(e.rain, 1),
                 band_value(e.rain, 25), band_value(e.rain, 50));
    CHECK(band_value(e.rain, 1) > 2 * band_value(e.rain, 25));
    CHECK(band_value(e.rain, 50) > band_value(e.rain, 25));
}

void cold_dry()
{
    const double c = global_rain(run_climate(with_insolation(0.8))), e = global_rain(run_climate(earth()));
    std::fprintf(stderr, "climate: global rain, 0.8 %.3f, Earth %.3f\n", c, e);
    CHECK(c < 0.6 * e);
}

void wet_gets_wetter()
{
    const ClimateBands h = run_climate(with_insolation(1.3)), e = run_climate(earth());
    // each against its own dry belt, which warming moves poleward
    const double rh = band_value(h.rain, 1) / band_value(h.rain, dry_belt_deg(h)), re = band_value(e.rain, 1) / band_value(e.rain, dry_belt_deg(e));
    std::fprintf(stderr, "climate: equator over dry belt, hot %.2f, Earth %.2f; dry belt hot %.0f, Earth %.0f deg\n", rh, re,
                 dry_belt_deg(h), dry_belt_deg(e));
    CHECK(rh > re);
    CHECK(dry_belt_deg(h) > dry_belt_deg(e));
}

// A cold world's rain is scarcer but keeps its shape: the rising air at the
// equator still rains most (it once fell to the storm tracks' 0.2 at -25 K).
void cold_tropics_wettest()
{
    const ClimateBands c = run_climate(with_insolation(0.9));
    std::fprintf(stderr, "climate: 0.9 rain, equator %.3f, 25 deg %.3f\n", band_value(c.rain, 1), band_value(c.rain, 25));
    CHECK(band_value(c.rain, 1) > 1.3 * band_value(c.rain, 25));
}

void demand_rises()
{
    CHECK(band_value(run_climate(with_insolation(1.3)).demand, 1) > 1.1 * band_value(run_climate(earth()).demand, 1));
    // Scheff and Frierson 2014: 4.5 % a K in the cold, 3 at Earth's mean, 1.5 in the heat.
    auto rate = [](double t) { return std::log(evaporative_demand(t + 0.5) / evaporative_demand(t - 0.5)); };
    CHECK_NEAR(evaporative_demand(288), 1, 1e-9);
    CHECK(rate(268) > 0.04 && rate(268) < 0.05 && std::abs(rate(288) - 0.03) < 0.002 && rate(306) > 0.012 && rate(306) < 0.018);
    // aridity_falls_slowly: a hotter world is drier for its rain, but not a
    // desert (the hot Eocene kept its rain forests), and never wetter.
    CHECK_NEAR(total_rain(0), 1, 1e-9);
    double last = 1;
    for (double dT = 1; dT <= 50; dT++) {
        const double wet = total_rain(dT) / evaporative_demand(288 + dT);
        CHECK(wet < last && wet > 0.7);
        last = wet;
    }
    // rain_total_kept: the pattern sharpens with warming but adds no rain.
    auto rain = [](const ClimateBands &c) {
        double r = 0, w = 0;
        for (int b = 0; b < CLIMATE_BANDS; b++) {
            const double a = std::cos(band_lat_deg(b) * M_PI / 180);
            r += a * c.rain[std::size_t(b)], w += a;
        }
        return r / w;
    };
    ClimateInput more = with_insolation(1.4);
    more.hadley_deg = with_insolation(1.05).hadley_deg;   // the same circulation before warming
    const ClimateBands warm = run_climate(with_insolation(1.05)), hot = run_climate(more);
    CHECK_NEAR(rain(hot) / rain(warm), total_rain(hot.global_mean_k - 288) / total_rain(warm.global_mean_k - 288), 1e-3);
}

void sheet_nye()
{
    CHECK_NEAR(sheet_thickness_km(1000, 9.81), 3.3, 0.15);
    CHECK_NEAR(sheet_thickness_km(1000, 3.71) / sheet_thickness_km(1000, 9.81), std::sqrt(9.81 / 3.71),
               0.02 * std::sqrt(9.81 / 3.71));
}

void ice_locks_water()
{
    const ClimateInput c = with_insolation(0.8), e = earth(), h = with_insolation(1.3);
    const double wc = land_ice_water_km(run_climate(c), c.land, 6371, 9.81),
                 we = land_ice_water_km(run_climate(e), e.land, 6371, 9.81),
                 wh = land_ice_water_km(run_climate(h), h.land, 6371, 9.81);
    std::fprintf(stderr, "climate: water in land ice, 0.8 %.3f km, Earth %.3f km, 1.3 %.3f km\n", wc, we, wh);
    CHECK(wc > 0.3);
    CHECK(we < 0.12);
    CHECK(wh == 0);
}

// The map (run_climate_map), on made-up land: `where` says what is land.
template <typename Where> ClimateMap on_map(ClimateInput in, Where where, ClimateBands *bands_out = nullptr, double radius_km = 6371)
{
    const int n = CLIMATE_MAP_N;
    std::vector<float> land(std::size_t(6) * n * n);
    std::vector<double> sum(CLIMATE_BANDS, 0.0), all(CLIMATE_BANDS, 0.0);
    std::size_t t = 0;
    for (int f = 0; f < 6; f++)
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++, t++) {
                const Vec3 d = cube_texel_direction(f, i, j, n);
                land[t] = where(latitude(d) * 180 / M_PI, longitude(d) * 180 / M_PI) ? 1.0f : 0.0f;
                const auto b = std::size_t(climate_band(d.y));
                sum[b] += land[t], all[b] += 1;
            }
    in.land.assign(CLIMATE_BANDS, 0.0);
    for (std::size_t b = 0; b < sum.size(); b++)
        in.land[b] = all[b] > 0 ? sum[b] / all[b] : 0;
    const ClimateBands bands = run_climate(in);
    if (bands_out)
        *bands_out = bands;
    const auto start = std::chrono::steady_clock::now();
    ClimateMap m = run_climate_map(in, bands, land, n, radius_km);
    std::fprintf(stderr, "map: %d years in %.2f s; mean %.1f K (bands %.1f)\n", m.years,
                 std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(), m.global_mean_k, bands.global_mean_k);
    return m;
}

double at(const ClimateMap &m, const std::vector<float> &v, double lat, double lon)
{
    const FacePoint p = cube_face_point(direction_from_lat_lon(lat * M_PI / 180, lon * M_PI / 180));
    const int i = std::min(int((p.a + 1) / 2 * m.n), m.n - 1), j = std::min(int((p.b + 1) / 2 * m.n), m.n - 1);
    return v[std::size_t((p.face * m.n + j) * m.n + i)];
}

// What the maps are tried on: 20-70 N, 110 degrees wide (Eurasia's size), sea elsewhere.
bool continent(double lat, double lon) { return lat > 20 && lat < 70 && lon > -55 && lon < 55; }

void map_tests()
{
    ClimateBands b;
    const ClimateMap m = on_map(earth(), continent, &b);
    auto swing_at = [&](double lon) { return at(m, m.t_warm, 55, lon) - at(m, m.t_cold, 55, lon); };
    std::fprintf(stderr, "continent at 55 N: swing sea %.0f, west coast %.0f, inland %.0f, east coast %.0f K; coldest west %.0f, inland %.0f, east %.0f; mean %.0f, %.0f, %.0f\n",
                 swing_at(-90), swing_at(-52), swing_at(15), swing_at(52), at(m, m.t_cold, 55, -52), at(m, m.t_cold, 55, 15),
                 at(m, m.t_cold, 55, 52), at(m, m.t_mean, 55, -52), at(m, m.t_mean, 55, 15), at(m, m.t_mean, 55, 52));
    CHECK(swing_at(15) > 1.5 * swing_at(-52));                             // interiors_swing (on Earth 3: coasts here are not mild enough yet)
    CHECK(at(m, m.t_cold, 55, -52) > at(m, m.t_cold, 55, 52) + 5);         // west_coasts_mild
    CHECK(at(m, m.t_warm, 55, 15) > at(m, m.t_warm, 55, -90) + 5);         // summers inland
    CHECK_NEAR(m.global_mean_k, b.global_mean_k, 3);
    // sheets_at_poles: an ice sheet lasts on a polar continent and not on a cold interior whose summers are warm.
    const ClimateMap polar = on_map(earth(), [](double lat, double lon) { return lat < -70 || continent(lat, lon); });
    std::fprintf(stderr, "snow less melt: 85 S %.0f, 65 N inland %.0f mm a year\n", at(polar, polar.snow_net, -85, 0), at(polar, polar.snow_net, 65, 15));
    CHECK(at(polar, polar.snow_net, -85, 0) > 0 && at(polar, polar.snow_net, 65, 15) < 0);
    // ice_edge: the sea inside it is as wide as the ice is on average.
    double inside = 0, frozen = 0;
    std::size_t c = 0;
    for (int f = 0; f < 6; f++)
        for (int j = 0; j < m.n; j++)
            for (int i = 0; i < m.n; i++, c++) {
                const Vec3 d = cube_texel_direction(f, i, j, m.n);
                if (continent(latitude(d) * 180 / M_PI, longitude(d) * 180 / M_PI))
                    continue;
                const double a = cube_texel_solid_angle(i, j, m.n) / (4 * M_PI);
                inside += m.sea_ice[c] >= m.ice_edge ? a : 0, frozen += a * m.sea_ice[c];
            }
    std::fprintf(stderr, "sea ice: %.4f of the world on average, %.4f inside its edge (frozen %.2f of the year)\n", frozen, inside, m.ice_edge);
    CHECK(frozen > 0 && std::abs(inside - frozen) < 0.003);
    // currents: the sea off the east coast, whose gyre runs poleward, is warmer than off the west.
    std::fprintf(stderr, "sea at 33 N: off the east coast %.1f, off the west %.1f K\n", at(m, m.t_mean, 33, 60), at(m, m.t_mean, 33, -60));
    CHECK(at(m, m.t_mean, 33, 60) > at(m, m.t_mean, 33, -60) + 1);
    // all_sea: nothing along a latitude, and the bands' own temperatures.
    ClimateBands sb;
    const ClimateMap sea = on_map(earth(), [](double, double) { return false; }, &sb);
    double along = 0, off = 0;
    for (double lat : {-75.0, -45.0, -10.0, 20.0, 60.0}) {
        for (double lon = -170; lon < 180; lon += 20)
            along = std::max(along, std::abs(at(sea, sea.t_mean, lat, lon) - at(sea, sea.t_mean, lat, 0)));
        off = std::max(off, std::abs(at(sea, sea.t_mean, lat, 0) - sb.t_mean[std::size_t(band_at(lat))]));
    }
    std::fprintf(stderr, "all sea: %.1f K along a latitude, %.1f K off the bands\n", along, off);
    CHECK(along < 3 && off < 5);   // a cell is 2.8 degrees, up to ~2 K across
    // Rain, on the same continent with a range down its western side, in the westerlies.
    {
        const int n = 64;
        std::vector<float> land(std::size_t(6) * n * n), high(land.size(), 0.0f);
        std::vector<double> area(land.size());
        std::size_t t = 0;
        for (int f = 0; f < 6; f++)
            for (int j = 0; j < n; j++)
                for (int i = 0; i < n; i++, t++) {
                    const Vec3 d = cube_texel_direction(f, i, j, n);
                    const double la = latitude(d) * 180 / M_PI, lo = longitude(d) * 180 / M_PI;
                    land[t] = continent(la, lo), area[t] = cube_texel_solid_angle(i, j, n);
                    if (land[t] > 0 && lo > -45 && lo < -38)
                        high[t] = 2.5f;
                }
        const std::vector<float> flat(land.size(), 0.0f);
        const RainMap r = run_rain_map(earth(), b, m, land, high, n, 6371), plain = run_rain_map(earth(), b, m, land, flat, n, 6371);
        auto rain = [&](const RainMap &q, double la, double lo) {
            const FacePoint p = cube_face_point(direction_from_lat_lon(la * M_PI / 180, lo * M_PI / 180));
            return double(q.rain[std::size_t((p.face * n + std::min(int((p.b + 1) / 2 * n), n - 1)) * n + std::min(int((p.a + 1) / 2 * n), n - 1))]);
        };
        double all = 0, wanted = 0, w = 0, least = 1e9;
        for (t = 0; t < land.size(); t++)
            all += area[t] * r.rain[t] / (4 * M_PI), least = std::min(least, double(r.rain[t]));
        for (int k = 0; k < CLIMATE_BANDS; k++)
            wanted += std::cos(band_lat_deg(k) * M_PI / 180) * b.rain[std::size_t(k)], w += std::cos(band_lat_deg(k) * M_PI / 180);
        std::fprintf(stderr, "rain at 48 N: windward %.2f, behind the range %.2f (no range %.2f), far inland %.2f; equator's sea %.2f, 25 N inland %.2f\n",
                     rain(r, 48, -44), rain(r, 48, -32), rain(plain, 48, -32), rain(r, 48, 20), rain(r, 0, 180), rain(r, 27, 10));
        CHECK(rain(r, 48, -44) > 1.5 * rain(r, 48, -32));              // range_shadows
        CHECK(rain(r, 48, -32) < 0.9 * rain(plain, 48, -32));
        CHECK(rain(plain, 48, 20) < rain(plain, 48, -50));             // interiors_dry
        CHECK(rain(r, 0, 180) > 3 * rain(r, 27, 10));                  // belts
        CHECK_NEAR(all, wanted / w, 0.01 * wanted / w);                // rain_total_kept
        CHECK(least >= 0);
    }
}

void map_extremes()
{
    // The tipping points hold.
    const ClimateMap cold = on_map(with_insolation(0.75), continent), hot = on_map(with_insolation(1.4), continent);
    CHECK(*std::min_element(cold.ice.begin(), cold.ice.end()) > 0.5f);
    CHECK(*std::max_element(hot.ice.begin(), hot.ice.end()) < 0.4f);
    // short_years_settle: untilted, the year's length changes nothing.
    ClimateInput still = earth();
    still.obliquity_deg = 0;
    const double plain = run_climate(still).global_mean_k;
    still.year_days = 12;
    const double brief = run_climate(still).global_mean_k;
    std::fprintf(stderr, "untilted: %.2f K with a 365-day year, %.2f with 12 days\n", plain, brief);
    CHECK_NEAR(plain, brief, 0.3);
}

void map_odd(int first, int last)
{
    // any_world: thick air, almost none, a world on its side, slow and fast days.
    struct { const char *name; double bar, tilt, hours, year, mean; } odd[] = {
        {"90 bar", 90, 3, 200, 225, 630}, {"0.01 bar", 0.01, 25, 24.6, 687, 255}, {"on its side", 1, 98, 24, 365, 288},
        {"slow", 1, 23, 960, 365, 288}, {"fast", 1, 23, 6, 365, 288}, {"short year", 3, 10, 20, 12, 288}};
    for (int k = first; k < last; k++) {
        const auto &o = odd[k];
        ClimateInput in = earth();
        in.atmosphere_bar = o.bar, in.obliquity_deg = o.tilt, in.rotation_h = o.hours, in.year_days = o.year, in.mean_k = o.mean;
        in.hadley_deg = hadley_edge_deg(o.hours, 1);
        ClimateBands bb;
        const ClimateMap w = on_map(in, continent, &bb);
        const auto [lo, hi] = std::minmax_element(w.t_k.begin(), w.t_k.end());
        const auto [blo, bhi] = std::minmax_element(bb.t_k.begin(), bb.t_k.end());
        std::fprintf(stderr, "%s: %.0f to %.0f K (bands' means %.0f to %.0f)\n", o.name, *lo, *hi, *blo, *bhi);
        CHECK(std::isfinite(w.global_mean_k) && std::abs(w.global_mean_k - bb.global_mean_k) < 6);
        CHECK(*lo > *blo - 60 && *hi < *bhi + 60);
    }
}

}   // namespace

// test_climate [bands|map|odd1|odd2]: a part of it, to run side by side; all without.
// ice_age_stops_short: a cool world open today had ice ages as deep as it could
// bear without freezing over; Earth's is the full push, and a snowball stays one.
void ice_age_stops_short()
{
    auto mean_ice = [](const ClimateBands &c) {
        double sum = 0;
        for (float x : c.ice)
            sum += x / CLIMATE_BANDS;
        return sum;
    };
    auto cool = [](double sun, double mean_k) {
        ClimateInput in;
        in.insolation = sun, in.mean_k = mean_k, in.obliquity_deg = 22, in.rotation_h = 21, in.water_km = 2;
        in.land.assign(CLIMATE_BANDS, 0.3);
        return in;
    };
    const ClimateInput edge = cool(0.93, 282.8);
    ClimateInput full = edge;
    full.mean_k -= ICE_AGE_COOLING_K;
    const ClimateBands today = run_climate(edge), age = ice_age_climate(edge, today);
    std::fprintf(stderr, "ice age: a cool world %.1f K, ice %.2f; in its ice age %.1f K, ice %.2f\n", today.global_mean_k, mean_ice(today), age.global_mean_k, mean_ice(age));
    CHECK(!today.snowball && run_climate(full).snowball);   // it is a world on the edge
    CHECK(!age.snowball && age.global_mean_k < today.global_mean_k - 2 && mean_ice(age) > mean_ice(today));
    ClimateInput e = earth(), cold = e;
    cold.mean_k -= ICE_AGE_COOLING_K;
    CHECK(ice_age_climate(e, run_climate(e)).t_mean == run_climate(cold).t_mean);
    const ClimateInput ball = cool(0.7, 250);
    CHECK(run_climate(ball).snowball && ice_age_climate(ball, run_climate(ball)).snowball);
}

// rain_follows_the_sun: turning holds the rain near the equator; a world
// turning slowly, and tilted, has its rain at the summer pole, an upright one not.
void rain_follows_the_sun()
{
    CHECK(rain_freedom(24, 6371) == 0 && rain_freedom(48, 6371) == 0);
    CHECK(rain_freedom(8 * 24, 6371) == 1 && rain_freedom(-5832, 6052) == 1);
    CHECK(rain_freedom(96, 6371) > 0.3 && rain_freedom(96, 6371) < 0.7);
    CHECK(rain_freedom(96, 2575) == 1);   // smaller, so slower ground
    auto at = [](const ClimateBands &c, double lat) { return double(c.rain[std::size_t((lat + 90) / 180 * CLIMATE_BANDS)]); };
    auto total = [](const ClimateBands &c) {
        double sum = 0, w = 0;
        for (int b = 0; b < CLIMATE_BANDS; b++)
            sum += c.rain[std::size_t(b)] * std::cos(band_lat_deg(b) * M_PI / 180), w += std::cos(band_lat_deg(b) * M_PI / 180);
        return sum / w;
    };
    ClimateInput in = earth(), slow = in;
    in.rotation_h = slow.rotation_h = 383, in.hadley_deg = slow.hadley_deg = 50, in.obliquity_deg = slow.obliquity_deg = 26.7;
    slow.slow = 1;
    const ClimateBands held = run_climate(in), free = run_climate(slow);
    std::fprintf(stderr, "climate: slow world's rain at 0, 30, 45, 80 deg: %.2f %.2f %.2f %.2f (held: %.2f %.2f %.2f %.2f)\n", at(free, 1), at(free, 30), at(free, 45),
                 at(free, 80), at(held, 1), at(held, 30), at(held, 45), at(held, 80));
    CHECK(at(free, 80) > 2 * at(free, 1) && at(free, -80) > 2 * at(free, 1) && at(held, 80) < at(held, 1));
    CHECK_NEAR(total(free) / total(held), 1, 0.01);
    slow.obliquity_deg = 3;
    const ClimateBands upright = run_climate(slow);
    CHECK(at(upright, 1) > 1 && at(upright, 80) < 0.1 * at(upright, 1));
}

// ice_grows_to_its_climate: from a full sea the sheets grow to what the climate
// on the coasts they leave can feed; short of freezing the sea if that would;
// not at all where the full sea freezes.
void ice_grows_to_its_climate()
{
    int asked = 0;
    auto grow = [&](double water, double start, auto want, double tips) {
        asked = 0;
        return grow_ice(water, start, [&](double l) { return asked++, IceWanted{want(l), l >= tips}; },
                        [](double a, double b) { return std::abs(a - b) < 0.002; });
    };
    const GrownIce mild = grow(2.7, 0, [](double l) { return 0.05 + 0.2 * l; }, 1);   // settles at 0.0625
    CHECK(!mild.frozen);
    CHECK_NEAR(mild.locked_km, 0.0625, 0.005);
    CHECK(asked <= 4);
    const GrownIce less = grow(2.7, 0.3, [](double l) { return 0.05 + 0.2 * l; }, 1);   // the same from over it
    CHECK(!less.frozen);
    CHECK_NEAR(less.locked_km, 0.0625, 0.005);
    // Past 0.3 it freezes; with no sea at all it is warm and has no ice, which is no answer.
    for (double start : {0.0, 0.2, 0.4}) {
        const GrownIce edge = grow(0.45, start, [](double l) { return l >= 0.44 ? 0 : 0.42 + 2 * l; }, 0.3);
        CHECK(!edge.frozen && edge.locked_km < 0.3 && edge.locked_km > 0.3 - 0.45 / 16);
    }
    for (double start : {0.0, 0.1}) {
        const GrownIce ball = grow(0.55, start, [](double) { return 2.0; }, 0);
        CHECK(ball.frozen && ball.locked_km == 0);
    }
    const GrownIce none = grow(3, 0, [](double) { return 0.0; }, 9);
    CHECK(!none.frozen && none.locked_km == 0 && asked == 1);
}

// thick_air_settles: under thick air the wind carries far more heat than mixing
// does, and the map still settles, near the bands' answer (it once ran away to no
// number at all, on a small, dim world with a long year).
void map_thick_air()
{
    for (double bar : {5.0, 20.0, 60.0}) {
        ClimateInput in;
        in.insolation = 0.15, in.obliquity_deg = 25.19, in.rotation_h = 24.62, in.gravity = 3.71, in.year_days = 1515;
        in.atmosphere_bar = bar, in.mean_k = 361, in.hadley_deg = 25, in.water_km = 0.5;
        ClimateBands b;
        const ClimateMap m = on_map(in, [](double lat, double lon) { return std::sin(lat * 0.2) * std::sin(lon * 0.1) > 0; }, &b, 3390);
        CHECK(std::all_of(m.t_k.begin(), m.t_k.end(), [](float k) { return std::isfinite(k); }));
        CHECK_NEAR(m.global_mean_k, b.global_mean_k, 1);
    }
}

int main(int argc, char **argv)
{
    const std::string part = argc > 1 ? argv[1] : "";
    if (part.empty() || part == "map")
        map_tests();
    if (part.empty() || part == "odd1")
        map_extremes(), map_thick_air(), map_odd(0, 2);
    if (part.empty() || part == "odd2")
        map_odd(2, 6);
    if (!part.empty() && part != "bands")
        return test_result("climate");
    earth_reference();
    earth_measured();
    land_swings_more();
    cooler_more_ice();
    snowball();
    sideways();
    retrograde_same();
    retrograde_belt();
    thick_air_flat();
    thin_air_stable();
    slow_day_flatter();
    rain_profile();
    cold_dry();
    wet_gets_wetter();
    cold_tropics_wettest();
    demand_rises();
    sheet_nye();
    ice_locks_water();
    ice_age_stops_short();
    ice_grows_to_its_climate();
    rain_follows_the_sun();
    {
        // dry_worlds_resist_freezing: the same light and air; with little sea there is no snow to whiten the
        // land, so it stays near its air's own temperature where a wetter world freezes over
        ClimateInput in;
        in.insolation = 1.1, in.atmosphere_bar = 0.7, in.mean_k = 283, in.obliquity_deg = 8, in.rotation_h = 12, in.hadley_deg = 23.6;
        in.land.assign(CLIMATE_BANDS, 0.97);
        const ClimateBands dry = run_climate(in);
        in.land.assign(CLIMATE_BANDS, 0.6);
        const ClimateBands wet = run_climate(in);
        std::fprintf(stderr, "climate: 3%% sea %.0f K, 40%% sea %.0f K\n", dry.global_mean_k, wet.global_mean_k);
        CHECK(!dry.snowball && dry.global_mean_k > in.mean_k - 12);
    }
    return test_result("climate");
}
