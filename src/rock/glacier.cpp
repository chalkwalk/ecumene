#include "rock/glacier.hpp"

#include <algorithm>
#include <cmath>

#include "rock/climate.hpp"

namespace ecumene::rock {

namespace {

constexpr double BALANCE = 6;         // m of ice a year more melt (or less) for each km down: ~0.006 a year on mid-latitude glaciers
constexpr double WEAR = 1e-4, WEAR_POWER = 0.65;   // m a year, by its speed in m a year (Cook et al. 2020)
constexpr double FULL_YEARS = 2.6e6 / 3;           // of the ice ages, how long ice stood at its full reach (ours)
constexpr double DEEPEST = 2;         // over its ice's thickness: a trough past that holds its ice too well to deepen (ours)
constexpr double FROZEN_K = 245, THAWED_K = 260;   // a year's mean over the ice at which its bed is frozen fast, and at which it all slides (ours)

constexpr double WASHED = 0.7;        // of what the ice drops, the share its meltwater carries off to the sea (ours)
constexpr double LOBE_KM = 80;        // how far its edge spreads and wanders, laying the rest

double smooth01(double x)
{
    x = std::clamp(x, 0.0, 1.0);
    return x * x * (3 - 2 * x);
}

}   // namespace

double glacier_width_km(double flux_km3) { return 2.4 * std::pow(std::max(flux_km3, 0.0), 0.25); }
double glacier_thick_km(double flux_km3) { return 0.2 * glacier_width_km(flux_km3); }

Glaciers glaciate(const Grid &g, std::vector<float> &h, std::vector<float> &sediment, const IceAge &age, double sea_km,
                  const std::vector<float> &soft, double most_km3)
{
    const std::size_t T = h.size();
    Glaciers out;
    out.dug_km.assign(T, 0.0f), out.laid_km = out.flux_km3 = out.dug_km;
    if (!age.any() || sea_km < -1e8)
        return out;
    // What each place gains or loses, m of ice a year, and how freely its ice slides.
    std::vector<double> gain(T), over(T), snows(T), slides(T);   // over: how far it stands over the snow line, km
    bool any = false;
    for (std::size_t t = 0; t < T; t++) {
        const double x = std::clamp((std::asin(std::clamp(g.dir[t].y, -1.0, 1.0)) * 180 / 3.14159265358979 + 90) / 180 * CLIMATE_BANDS - 0.5, 0.0, CLIMATE_BANDS - 1.001);
        const std::size_t b = std::size_t(x);
        auto here = [&](const std::vector<double> &v) { return v[b] + (v[b + 1] - v[b]) * (x - double(b)); };
        const double up = std::max(double(h[t]) - sea_km, 0.0);
        over[t] = up - here(age.line_km), snows[t] = here(age.snow_m);
        gain[t] = std::min(over[t] * BALANCE, snows[t]);
        slides[t] = smooth01((here(age.mean_k) - age.lapse_k_km * up - FROZEN_K) / (THAWED_K - FROZEN_K));
        any |= gain[t] > 0 && double(h[t]) > sea_km;
    }
    if (!any)
        return out;

    // Down the land, from every head to the sea: ice gathers and melts, digs,
    // and drops its load in step with its melting.
    const Routing r = route(g, h, std::vector<float>(T, 1.0f), sea_km);
    std::vector<double> ice(T, 0.0), load(T, 0.0), laid(T, 0.0);   // km3 a year; km3; km
    const double texel_km = std::sqrt(g.area_km2[T / 2]);
    // The ice that stands with the snow line `higher` km up. Where that is more
    // than the world has, the air dries and the line climbs until it isn't.
    auto stands = [&](double higher) {
        std::fill(ice.begin(), ice.end(), 0.0);
        double km3 = 0;
        for (std::size_t k = T; k-- > 0;) {
            const uint32_t t = r.order[k], to = r.receiver[t];
            if (double(h[t]) <= sea_km)
                continue;
            const double falls = std::min((over[t] - higher) * BALANCE, snows[t]) * 1e-3 * g.area_km2[t];
            const double left = std::max(ice[t] + falls, 0.0), flux = 0.5 * (ice[t] + left);
            if (flux > 0)
                km3 += glacier_thick_km(flux) * g.area_km2[t] * std::min(1.0, glacier_width_km(flux) / texel_km);
            if (to != t)
                ice[to] += left;
        }
        std::fill(ice.begin(), ice.end(), 0.0);
        return km3;
    };
    out.ice_km3 = stands(0);
    if (out.ice_km3 > most_km3) {
        double fits = *std::max_element(over.begin(), over.end()), more = 0;
        for (int k = 0; k < 12; k++) {
            const double mid = 0.5 * (fits + more);
            (stands(mid) > most_km3 ? more : fits) = mid;
        }
        out.ice_km3 = stands(fits);
        for (std::size_t t = 0; t < T; t++)
            gain[t] = std::min((over[t] - fits) * BALANCE, snows[t]);
    }
    double land = 0, under = 0;
    for (std::size_t k = T; k-- > 0;) {
        const uint32_t t = r.order[k], to = r.receiver[t];
        if (double(h[t]) <= sea_km) {   // afloat: its load goes to the sea floor
            out.to_sea_km3 += load[t];
            continue;
        }
        land += g.area_km2[t];
        const double came = ice[t], full = came + std::max(gain[t], 0.0) * 1e-3 * g.area_km2[t];
        const double left = std::max(came + gain[t] * 1e-3 * g.area_km2[t], 0.0);
        if (full > 0) {
            const double flux = 0.5 * (came + left) > 0 ? 0.5 * (came + left) : 0.0, wide = glacier_width_km(flux), thick = glacier_thick_km(flux);
            if (flux > 0) {
                under += g.area_km2[t];
                const double speed = flux / (wide * thick) * 1000, deepest = DEEPEST * thick;   // m a year
                const double wear = WEAR * std::pow(speed, WEAR_POWER) * FULL_YEARS / 1000 * slides[t];
                const double dug = deepest * (1 - std::exp(-wear / deepest)) * std::min(1.0, wide / texel_km);
                out.dug_km[t] = float(dug), out.flux_km3[t] = float(flux);
                out.dug_km3 += dug * g.area_km2[t];
                load[t] += dug * g.area_km2[t];
            }
            const double drops = load[t] * (1 - left / full);
            laid[t] = drops * (1 - WASHED) / g.area_km2[t];
            out.laid_km3 += drops * (1 - WASHED), out.to_sea_km3 += drops * WASHED, load[t] -= drops;
        }
        if (to == t) {   // nowhere further to go
            laid[t] += load[t] / g.area_km2[t];
            out.laid_km3 += load[t];
        } else {
            ice[to] += left, load[to] += load[t];
        }
    }
    // Spread over the land within a hundred km or so, neighbour to neighbour, none lost.
    const int passes = std::min(int(std::ceil(2 * std::pow(LOBE_KM / texel_km, 2))), 60);
    std::vector<double> moved(T);
    auto spread = [&](std::vector<double> &v) {
        for (int p = 0; p < passes; p++) {
            std::fill(moved.begin(), moved.end(), 0.0);
            for (uint32_t t = 0; t < T; t++) {
                if (double(h[t]) <= sea_km)
                    continue;
                uint32_t nb[8];
                const int m = neighbours(g, t, nb);
                for (int k = 0; k < m; k++)
                    if (nb[k] > t && double(h[nb[k]]) > sea_km && v[t] != v[nb[k]]) {
                        const double runs = 0.11 * (v[t] - v[nb[k]]) * std::min(g.area_km2[t], g.area_km2[nb[k]]);
                        moved[t] -= runs / g.area_km2[t], moved[nb[k]] += runs / g.area_km2[nb[k]];
                    }
            }
            for (std::size_t t = 0; t < T; t++)
                v[t] += moved[t];
        }
    };
    // Between walls about as high as it is thick, ice cuts its trough where it
    // runs. Over lower ground it is a sheet, and scours the breadth of it, the
    // soft rock deeper: the hollows that fill as lakes.
    std::vector<double> round(h.begin(), h.end()), sheet(T, 0.0);
    spread(round);
    double before = 0, after = 0;
    for (std::size_t t = 0; t < T; t++)
        if (out.dug_km[t] > 0) {
            const double walls = std::max(round[t] - h[t], 0.0) / glacier_thick_km(out.flux_km3[t]);
            sheet[t] = out.dug_km[t] * (1 - smooth01((walls - 0.2) / 0.6));
            out.dug_km[t] -= float(sheet[t]);
            before += sheet[t] * g.area_km2[t];
        }
    spread(sheet);
    for (std::size_t t = 0; t < T; t++) {
        if (!soft.empty())
            sheet[t] *= soft[t];
        after += sheet[t] * g.area_km2[t];
    }
    for (std::size_t t = 0; t < T; t++)
        out.dug_km[t] += float(after > 0 ? sheet[t] * before / after : 0);
    spread(laid);
    for (std::size_t t = 0; t < T; t++) {
        out.laid_km[t] = float(std::max(laid[t], 0.0));
        h[t] += out.laid_km[t] - out.dug_km[t];
        sediment[t] = std::max(sediment[t] - out.dug_km[t], 0.0f) + out.laid_km[t];
    }
    out.ice_share = land > 0 ? under / land : 0;
    return out;
}

}   // namespace ecumene::rock
