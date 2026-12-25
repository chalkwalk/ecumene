// The climate model (src/rock/climate.*): a seasonal energy-balance model by
// latitude. On the CPU, no GPU needed.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "check.hpp"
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
    CHECK(ice_edge_deg(e) > 55 && ice_edge_deg(e) < 75);
    CHECK(!e.snowball);
    CHECK(e.t_k.size() == std::size_t(CLIMATE_BANDS) * CLIMATE_STEPS);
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
    const double rh = band_value(h.rain, 1) / band_value(h.rain, 25), re = band_value(e.rain, 1) / band_value(e.rain, 25);
    std::fprintf(stderr, "climate: equator/25 rain, hot %.2f, Earth %.2f; dry belt hot %.0f, Earth %.0f deg\n", rh, re,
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

}   // namespace

int main()
{
    earth_reference();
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
