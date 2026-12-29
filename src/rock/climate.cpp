#include "rock/climate.hpp"

#include "rock/cells.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>

#include "core/cube.hpp"
#include "core/derive.hpp"
#include "rock/weather.hpp"

namespace ecumene::rock {

namespace {

constexpr double PI = 3.14159265358979323846;
constexpr double SOLAR = 1361;            // W m^-2 at Earth
constexpr double B_OLR = 2.1;             // W m^-2 K^-1 (North, Cahalan and Coakley 1981)
constexpr double D_EARTH = 0.66;          // W m^-2 K^-1, meridional diffusion (EOS-ESTM, Table 9; D/B 0.31, North et al. 1981)
constexpr double C_GROUND = 1e6;          // J m^-2 K^-1: half a metre of rock (this and the next two: EOS-ESTM, Table 3)
constexpr double C_COLUMN = 10.1e6;       // a bar of air at Earth's gravity, over land and sea
constexpr double C_WATER = 2.1e8;         // a 50 m mixed layer
constexpr double C_SEA_ICE = 10.5e6;      // sea ice
constexpr double SEA_FREEZES_K = 271.35;
constexpr double EXCHANGE = 10;           // W m^-2 K^-1, land and sea of one band trading heat (ours)
constexpr double ALBEDO_REF = 0.29;       // where the greenhouse is set: Earth's, measured (CERES)
// Sunlight sent back (EOS-ESTM: Biasiotti et al. 2022, Table 7 and Eqs. 2-13).
// The lower the sun, the more: an ice-free pole is already bright, so ice
// there changes less than it would under a high sun.
constexpr double ALBEDO_LAND = 0.20, ALBEDO_LAND_ICE = 0.70, ALBEDO_SEA_ICE = 0.55;   // at a sun 60 degrees from overhead
constexpr double ALBEDO_CLOUD = 0.44, CLOUD_SLOPE = -0.67;
constexpr double CLOUD_LAND = 0.55, CLOUD_SEA = 0.72, CLOUD_ICE = 0.56;   // the share under cloud (King et al. 2013)
constexpr double ICE_RUNS_AWAY = 1 / 3.0; // of the sea still open: ice nearer the equator than ~20 degrees never rests there but runs on (North et al. 1981), and a map may stop on its way
constexpr int MAX_YEARS = 60;
constexpr double EARTH_K = 288, EARTH_RADIUS_KM = 6371;
constexpr double DRAWS_RAIN = 0.85;       // of the day's strongest sunlight anywhere: what draws the rain to it where nothing holds the belt (ours)
constexpr double RAIN_MM_YR = 2000;       // rain's unit: the equator's, about 2 m a year on Earth
constexpr double DEGREE_DAY_MM = 8;       // snow melted a day per K above freezing
constexpr double TAU0_PA = 50e3;          // a plastic ice sheet's yield stress (Nye 1951; Paterson 1994)
constexpr double RHO_ICE = 917;
constexpr double SHEET_IN_KM = 200, SHEET_STANDS = 0.7;   // a sheet is judged this far in from its edge; the rock under it sinks by the rest

double smooth01(double x)
{
    x = std::clamp(x, 0.0, 1.0);
    return x * x * (3 - 2 * x);
}

// The land's share under ice, year round or in its season, by the year's mean
// temperature (EOS-ESTM Eq. 4, fitted to MODIS's ice and ERA5's temperatures).
// The year's, not the day's: a polar summer doesn't clear a sheet.
double land_ice_share(double year_k)
{
    return std::pow(1 + 8 * std::exp(std::min(1.2 * (year_k - 265.15), 100.0)), -1 / 8.0);
}
// The sea's, now: it starts to freeze where sea water does, and a band or a
// cell is all ice a few degrees below that.
double sea_ice_share(double t) { return smooth01((SEA_FREEZES_K - t) / 4); }
// The heat it takes to warm it, a K: ice shuts the air off from the water, so
// it chills and warms nearly as land does.
double water_heat(double ice) { return C_WATER + (C_SEA_ICE - C_WATER) * ice; }

// What a surface of albedo a (at mu = 0.5) sends back under a sun of cosine mu
// (Briegleb 1992), and open water (Enomoto 2007).
double ground_albedo(double a, double mu) { return a * 1.1 / (1 + 0.2 * mu); }
double water_albedo(double mu)
{
    return 0.026 / (1.1 * std::pow(mu, 1.7) + 0.065) + 0.15 * (mu - 0.1) * (mu - 0.5) * (mu - 1);
}

// The same with `cover` of it under cloud, where the light goes back and forth
// between the cloud and the ground.
double under_cloud(double ground, double cover, double mu, double t)
{
    const double cloud = std::clamp(ALBEDO_CLOUD + CLOUD_SLOPE * (mu - 0.5), 0.0, 0.95);
    const double through = 0.90 - 0.05 * std::tanh((t - 263.15) / 10);
    const double both = cloud + (1 - cloud) * (1 - ALBEDO_CLOUD) / ALBEDO_CLOUD *
                                    (1 / (1 - through * through * ground * ALBEDO_CLOUD) - 1);
    const double c = std::clamp(cover, 0.0, 1.0);
    return (1 - c) * ground + c * both;
}

// A land's or a sea's whole albedo, with `ice` of it frozen; `cloud` is its
// cloudiness over the usual.
double land_albedo(double ice, double cloud, double mu, double t)
{
    return (1 - ice) * under_cloud(ground_albedo(ALBEDO_LAND, mu), CLOUD_LAND * cloud, mu, t) +
           ice * under_cloud(ground_albedo(ALBEDO_LAND_ICE, mu), CLOUD_ICE * cloud, mu, t);
}
double sea_albedo(double ice, double cloud, double mu, double t)
{
    return (1 - ice) * under_cloud(water_albedo(mu), CLOUD_SEA * cloud, mu, t) +
           ice * under_cloud(ground_albedo(ALBEDO_SEA_ICE, mu), CLOUD_ICE * cloud, mu, t);
}

// The daily mean sunlight at latitude phi when the sun stands at declination
// delta, as a share of the solar constant (Berger 1978).
double daily_sun(double phi, double delta)
{
    const double c = std::clamp(-std::tan(phi) * std::tan(delta), -1.0, 1.0);
    const double h0 = std::acos(c);
    return (h0 * std::sin(phi) * std::sin(delta) + std::cos(phi) * std::cos(delta) * std::sin(h0)) / PI;
}

// The sun's height (the cosine of its angle from overhead) that day, by the light it brings.
double daily_height(double phi, double delta)
{
    const double x = std::sin(phi) * std::sin(delta), y = std::cos(phi) * std::cos(delta);
    const double h0 = std::acos(std::clamp(-std::tan(phi) * std::tan(delta), -1.0, 1.0));
    const double light = x * h0 + y * std::sin(h0);
    const double by_height = x * x * h0 + 2 * x * y * std::sin(h0) + y * y * (h0 / 2 + std::sin(2 * h0) / 4);
    return light > 1e-9 ? std::clamp(by_height / light, 0.01, 1.0) : 0.01;
}

// Thomas algorithm: a x[i-1] + b x[i] + c x[i+1] = d.
void tridiagonal(std::vector<double> a, std::vector<double> b, std::vector<double> c, std::vector<double> &d)
{
    const std::size_t n = d.size();
    for (std::size_t i = 1; i < n; i++) {
        const double m = a[i] / b[i - 1];
        b[i] -= m * c[i - 1];
        d[i] -= m * d[i - 1];
    }
    d[n - 1] /= b[n - 1];
    for (std::size_t i = n - 1; i-- > 0;)
        d[i] = (d[i] - c[i] * d[i + 1]) / b[i];
}

// Rain by latitude as the general circulation lays it out (rock_surface.comp's
// curve): rising air at the equator, dry highs near the Hadley edge H, storm
// tracks near 1.6 H. Warming widens the cells (~0.5 deg a K; Lu, Vecchi and
// Reichler 2007) and sharpens the pattern: the wet wetter, the dry drier
// (Held and Soden 2006).
double rain_shape(double lat, double hadley, double dT)
{
    const double H = std::clamp(hadley + 0.5 * dT, 10.0, 85.0), a = std::abs(lat);
    const double storms = 0.6 * (1 - smooth01((1.57 * H - 80) / 10));
    const double highs = std::exp(-std::pow((a - H) / (0.35 * H), 2));
    // The sharpening is warming's (Held and Soden); a cold world keeps
    // Earth's shape and is drier only through the total. (Applied both
    // ways, a cold world's equator lost its rain to the storm tracks.)
    const double w = std::max(dT, 0.0);
    const double r = 0.2 * std::max(1 - 0.02 * w * highs, 0.0) +
                     0.85 * (1 + 0.04 * w) * std::exp(-std::pow(lat / (0.43 * H), 2)) +
                     storms * std::exp(-std::pow((a - 1.57 * H) / (0.47 * H), 2));
    return std::max(r, 0.0);
}

}   // namespace

double rain_freedom(double rotation_h, double radius_km)
{
    const double days = std::abs(rotation_h) / 24 * EARTH_RADIUS_KM / std::max(radius_km, 1.0);
    return smooth01(std::log2(std::max(days, 1e-3) / 2) / 2);
}

double evaporative_demand(double t_k)
{
    // d ln E / dT = 0.06 / (1 + e^x), x = 0.06 (T - 288): 0.75 of the slope
    // near 270 K, half at 288, a quarter at 306.
    return 2 / (1 + std::exp(-0.06 * (t_k - EARTH_K)));
}

double total_rain(double dT)
{
    return dT < 0 ? std::exp(0.07 * dT) : 1 + 0.5 * (1 - std::exp(-0.04 * dT));
}

double sheet_thickness_km(double half_width_km, double gravity)
{
    return std::sqrt(2 * TAU0_PA * std::max(half_width_km, 0.0) * 1000 / (RHO_ICE * std::max(gravity, 0.01))) / 1000;
}

// A sheet makes its own cold: its surface stands high, and once there it
// outlasts summers that would melt the same snow on bare ground. An ice age has
// laid one wherever one can last.
static double colder_up_k(const ClimateInput &in)
{
    return lapse_k_per_km(in.atmosphere_bar) * SHEET_STANDS * sheet_thickness_km(SHEET_IN_KM, in.gravity);
}

double land_ice_water_km(const ClimateBands &c, const std::vector<double> &land, double radius_km, double gravity)
{
    const int N = CLIMATE_BANDS;
    if (c.snow_net.size() != std::size_t(N) || land.size() != std::size_t(N))
        return 0;
    const double band_km = PI * radius_km / N;
    double water = 0;
    // Each hemisphere's sheet: from the pole equatorward, past where snow
    // outlasts the melt, as far as the ice flowing out can feed its melting
    // edge (all its snow, less all its melt, still over nothing: Weertman 1961).
    for (int hemi = 0; hemi < 2; hemi++) {
        double area = 0, width = 0, balance = 0;   // area as a share of the sphere
        for (int k = 0; k < N / 2; k++) {
            const int b = hemi == 0 ? k : N - 1 - k;
            const double l = std::clamp(land[std::size_t(b)], 0.0, 1.0);
            const double lo = band_lat_deg(b) - 90.0 / N, hi = band_lat_deg(b) + 90.0 / N;
            const double here = l * 0.5 * std::abs(std::sin(hi * PI / 180) - std::sin(lo * PI / 180));
            const double net = here * c.snow_net[std::size_t(b)];
            if (net < 0 && balance + net < 0) {   // the last band, as far as the ice reaches into it
                const double part = std::clamp(balance / -net, 0.0, 1.0);
                area += part * here;
                width += part * l * band_km;
                break;
            }
            balance += net;
            area += here;
            width += l * band_km;
        }
        // A parabolic sheet holds two thirds of its centre's height over its area.
        water += area * 2.0 / 3.0 * sheet_thickness_km(width, gravity) * (RHO_ICE / 1000);
    }
    return water;
}

GrownIce grow_ice(double water_km, double start_km, const std::function<IceWanted(double)> &at,
                  const std::function<bool(double, double)> &same)
{
    double l = std::clamp(start_km, 0.0, water_km), best = 0;
    double stands = -1, tips = -1;   // the most ice seen to want more, and the least seen to freeze the sea
    for (int k = 0; k < 12; k++) {
        const IceWanted w = at(l);
        if (w.frozen) {
            if (l <= 0)
                return {0, true};
            tips = l;
            if (stands < 0) {
                l = l < water_km / 16 ? 0 : l / 2;
                continue;
            }
        } else {
            best = l;
            const double want = std::clamp(w.km, 0.0, water_km);
            if (same(l, want))
                return {l, false};
            if (want < l) {   // more than it can feed
                l = stands < 0 ? want : std::max(want, 0.5 * (stands + l));
                continue;
            }
            stands = l;
            // Never past half the sea that is left: one gone whole is warm, and
            // wants no ice, but the way there is through a frozen one.
            const double next = std::min(want, 0.5 * (l + water_km));
            if (tips < 0 || next < tips) {
                l = next;
                continue;
            }
        }
        if (tips - stands < water_km / 16)
            return {stands, false};
        l = 0.5 * (stands + tips);
    }
    return {best, false};
}

int climate_band(double sin_lat)
{
    const double lat = std::asin(std::clamp(sin_lat, -1.0, 1.0)) * 180 / PI;
    return std::clamp(int((lat + 90) / 180 * CLIMATE_BANDS), 0, CLIMATE_BANDS - 1);
}

std::vector<double> land_by_band(const std::vector<float> &h, const std::vector<double> &area,
                                 const std::vector<int> &band, double level)
{
    std::vector<double> l(CLIMATE_BANDS, 0.0), w(CLIMATE_BANDS, 0.0);
    for (std::size_t t = 0; t < h.size(); t++) {
        w[std::size_t(band[t])] += area[t];
        if (h[t] >= level)
            l[std::size_t(band[t])] += area[t];
    }
    for (std::size_t b = 0; b < l.size(); b++)
        l[b] = w[b] > 0 ? l[b] / w[b] : 0;
    return l;
}

double band_lat_deg(int b) { return -90 + 180.0 * (b + 0.5) / CLIMATE_BANDS; }

ClimateBands run_climate(const ClimateInput &in)
{
    const int N = CLIMATE_BANDS, S = CLIMATE_STEPS;
    const double dphi = PI / N;
    const double eps = in.obliquity_deg * PI / 180;
    const double dt = std::max(in.year_days, 1.0) * 86400.0 / S;
    std::vector<double> land(N, 0.0), phi(N), cosb(N), coupling(N + 1, 0.0);
    for (int b = 0; b < N; b++) {
        land[b] = in.land.size() == std::size_t(N) ? std::clamp(in.land[std::size_t(b)], 0.0, 1.0) : 0.0;
        phi[b] = band_lat_deg(b) * PI / 180;
        cosb[b] = std::cos(phi[b]);
    }
    // Snow needs a sea to come from. On a nearly dry world less falls than the
    // dry air takes up again, and frozen ground stays bare (Antarctica's dry
    // valleys), so such worlds resist freezing over (Abe et al. 2011). Cloud thins with it.
    double sea = 0, all = 0;
    for (int b = 0; b < N; b++)
        sea += cosb[b] * (1 - land[b]), all += cosb[b];
    const double snowy = smooth01(sea / all / SNOWY_SEA);
    // Diffusion grows with the air's mass and with the Hadley cell's reach
    // (a slow spin carries heat further).
    const double D = D_EARTH * std::pow(in.hadley_deg / 30, 2) * std::sqrt(std::max(in.atmosphere_bar, 0.0));
    for (int k = 1; k < N; k++)
        coupling[k] = D * std::cos(-PI / 2 + k * dphi) / (dphi * dphi);   // at the edge between k-1 and k
    // The air's column warms and cools with what is under it.
    const double column = C_COLUMN * std::max(in.atmosphere_bar, 0.0) * 9.81 / std::max(in.gravity, 0.01);
    const double C_LAND = C_GROUND + column;
    // Sunlight through the year, per band (the sun's longitude through a circular orbit).
    std::vector<double> sun(std::size_t(N) * S), height(std::size_t(N) * S);
    for (int s = 0; s < S; s++) {
        const double delta = std::asin(std::sin(eps) * std::sin(2 * PI * (s + 0.5) / S));
        for (int b = 0; b < N; b++) {
            sun[std::size_t(b) * S + s] = SOLAR * in.insolation * daily_sun(phi[b], delta);
            height[std::size_t(b) * S + s] = daily_height(phi[b], delta);
        }
    }
    // The greenhouse: A set so a world of the reference albedo sits at mean_k.
    const double A = SOLAR * in.insolation / 4 * (1 - ALBEDO_REF) - B_OLR * in.mean_k;

    const double start_k = in.mean_k + (in.from_ice ? -60 : 30);
    std::vector<double> tl(N, start_k), ts(N, start_k);
    std::vector<double> annual(N, 0.0), last(N, 1e9);
    ClimateBands out;
    out.t_k.assign(std::size_t(N) * S, 0.0f);
    std::vector<double> cloud(N, 1.0), land_k(std::size_t(N) * S);
    std::vector<double> year_l(N, start_k), year_s(N, start_k), ice_l(N), ice_s(N);   // each column's last year, and its ice
    double global = in.mean_k;
    const double part = std::min(in.year_days / 365.25, 1.0);   // the sea takes years of 365 days to settle, however short its own
    const int most_years = std::min(int(MAX_YEARS / std::max(part, 1e-3)), 20000);
    for (int year = 0; year < most_years; year++) {
        {
            // Cloud follows the rain's pattern; its global share stays the
            // same (whether more cloud warms or cools is not settled).
            double mean = 0, w = 0;
            for (int b = 0; b < N; b++) {
                cloud[b] = rain_shape(band_lat_deg(b), in.hadley_deg, global - EARTH_K);
                mean += cosb[b] * cloud[b];
                w += cosb[b];
            }
            mean = std::max(mean / w, 1e-9);
            for (int b = 0; b < N; b++)
                cloud[b] = std::clamp((0.5 + 0.5 * snowy) * (0.5 + 0.5 * cloud[b] / mean), 0.1, 1.7);   // half over a dry world
        }
        std::fill(annual.begin(), annual.end(), 0.0);
        for (int b = 0; b < N; b++) {
            ice_l[b] = snowy * land_ice_share(year_l[b]);
            ice_s[b] = 0;
        }
        std::vector<double> sum_l(N, 0.0), sum_s(N, 0.0);
        for (int s = 0; s < S; s++) {
            // Each band's columns: absorbed sunlight, outgoing heat, and the
            // heat land and sea trade (implicit, a 2x2 solve per band), as they
            // would end alone and what a W/m2 brought from beside would add.
            std::vector<double> l0(N), l1(N), s0(N), s1(N), mean0(N), mean1(N);
            for (int b = 0; b < N; b++) {
                const double l = land[b], q = sun[std::size_t(b) * S + s];
                const double mu = height[std::size_t(b) * S + s];
                const double iced = sea_ice_share(ts[b]), C_SEA = water_heat(iced) + column;
                ice_s[b] += iced / S;
                const double fl = q * (1 - land_albedo(ice_l[b], cloud[b], mu, year_l[b])) - A;
                const double fs = q * (1 - sea_albedo(iced, cloud[b], mu, year_s[b])) - A;
                // (C/dt + B + nu') T' - nu' T_other' = C/dt T + f
                const double kl = EXCHANGE * (1 - l), ks = EXCHANGE * l;
                const double a11 = C_LAND / dt + B_OLR + kl, a12 = -kl, r1 = C_LAND / dt * tl[b] + fl;
                const double a22 = C_SEA / dt + B_OLR + ks, a21 = -ks, r2 = C_SEA / dt * ts[b] + fs;
                const double det = a11 * a22 - a12 * a21;
                l0[b] = (r1 * a22 - a12 * r2) / det, l1[b] = (a22 - a12) / det;
                s0[b] = (a11 * r2 - a21 * r1) / det, s1[b] = (a11 - a21) / det;
                mean0[b] = l * l0[b] + (1 - l) * s0[b], mean1[b] = l * l1[b] + (1 - l) * s1[b];
            }
            // The heat carried poleward, by the bands' means as the step ends,
            // solved with it: in two steps, one after the other, the climate would
            // settle by how long a step is.
            std::vector<double> lo(N), di(N), up(N), m_end = mean0;
            for (int b = 0; b < N; b++) {
                lo[b] = -mean1[b] * coupling[b] / cosb[b];
                up[b] = -mean1[b] * coupling[b + 1] / cosb[b];
                di[b] = 1 - lo[b] - up[b];
            }
            tridiagonal(lo, di, up, m_end);
            for (int b = 0; b < N; b++) {
                const double brought = (m_end[b] - mean0[b]) / mean1[b], m = m_end[b];
                tl[b] = l0[b] + l1[b] * brought;
                ts[b] = s0[b] + s1[b] * brought;
                out.t_k[std::size_t(b) * S + s] = float(m);
                land_k[std::size_t(b) * S + s] = tl[b];
                annual[b] += m / S;
                sum_l[b] += tl[b] / S;
                sum_s[b] += ts[b] / S;
            }
        }
        year_l = sum_l, year_s = sum_s;
        double worst = 0, gsum = 0, gw = 0;
        for (int b = 0; b < N; b++) {
            gsum += cosb[b] * annual[b];
            gw += cosb[b];
        }
        global = gsum / gw;
        for (int b = 0; b < N; b++)
            worst = std::max(worst, std::abs(annual[b] - last[b]));
        std::copy(annual.begin(), annual.end(), last.begin());
        if (worst < 0.01 * part)
            break;
    }

    out.t_mean.resize(N);
    out.t_warm.resize(N);
    out.t_cold.resize(N);
    out.ice.resize(N);
    out.rain.assign(N, 0.0f);
    out.demand.assign(N, 0.0f);
    out.snow_net.assign(N, 0.0f), out.snow_line_km.assign(N, 0.0f), out.snow_m.assign(N, 0.0f);
    const double lapse = lapse_k_per_km(in.atmosphere_bar);
    double sum = 0, wsum = 0;
    out.snowball = true;
    for (int b = 0; b < N; b++) {
        const auto first = out.t_k.begin() + std::ptrdiff_t(b) * S;
        out.t_mean[b] = float(annual[b]);
        out.t_warm[b] = *std::max_element(first, first + S);
        out.t_cold[b] = *std::min_element(first, first + S);
        const double ice = land[b] * ice_l[b] + (1 - land[b]) * ice_s[b];
        out.ice[b] = float(ice);
        out.snowball = out.snowball && ice > 0.5;
        sum += cosb[b] * annual[b];
        wsum += cosb[b];
    }
    out.global_mean_k = sum / wsum;
    out.cloud = cloud;
    out.sunlight.assign(N, 0.0f);
    double lit = 0;
    for (int b = 0; b < N; b++)
        for (int s = 0; s < S; s++)
            out.sunlight[b] += float(sun[std::size_t(b) * S + s] / S), lit += cosb[b] * sun[std::size_t(b) * S + s] / S / wsum;
    for (float &x : out.sunlight)
        x = float(x / std::max(lit, 1e-9));
    // Rain: its pattern times the world's total. The demand on it: evaporation's.
    const double dT = out.global_mean_k - EARTH_K;
    // Warming's sharpening and widening move the rain about; they add none of
    // their own to the total (they did, before 2026-12-24: +68 % from 298 to 324 K).
    double total = total_rain(dT);
    if (dT > 0) {
        double earths = 0, warm = 0;
        for (int b = 0; b < N; b++) {
            earths += cosb[b] * rain_shape(band_lat_deg(b), in.hadley_deg, 0);
            warm += cosb[b] * rain_shape(band_lat_deg(b), in.hadley_deg, dT);
        }
        total *= earths / warm;
    }
    std::vector<double> falls(N);
    double held = 0;
    for (int b = 0; b < N; b++)
        falls[b] = total * rain_shape(band_lat_deg(b), in.hadley_deg, dT), held += cosb[b] * falls[b];
    if (in.slow > 0) {
        // Where the ground turns slowly each season's rain falls under its
        // strongest sun, the summer pole's too; as much over the year.
        std::vector<double> sunny(N, 0.0);
        for (int s = 0; s < S; s++) {
            double most = 0, sum = 0;
            for (int b = 0; b < N; b++)
                most = std::max(most, sun[std::size_t(b) * S + s]);
            auto drawn = [&](int b) { return std::max(sun[std::size_t(b) * S + s] / most - DRAWS_RAIN, 0.0); };
            for (int b = 0; b < N; b++)
                sum += cosb[b] * drawn(b);
            for (int b = 0; b < N; b++)
                sunny[b] += held * drawn(b) / sum / S;
        }
        for (int b = 0; b < N; b++)
            falls[b] += std::min(in.slow, 1.0) * (sunny[b] - falls[b]);
    }
    const double days = std::max(in.year_days, 1.0) / S, up_k = colder_up_k(in);
    for (int b = 0; b < N; b++) {
        out.rain[b] = float(falls[b]);
        out.demand[b] = float(evaporative_demand(annual[b]));
        // Snow on a sheet there: what falls below freezing, less what melts above it.
        double net = 0;
        for (int st = 0; st < S; st++) {
            const double t = land_k[std::size_t(b) * S + st] - up_k;
            if (t < 273.15)
                net += snowy * out.rain[b] * RAIN_MM_YR * days / 365.25;
            else
                net -= DEGREE_DAY_MM * (t - 273.15) * days;
        }
        out.snow_net[b] = float(net);   // on land if there were any: a sheet's run crosses seaward bands
        out.snow_m[b] = float(snowy * out.rain[b] * RAIN_MM_YR / 1000);
        // Bare ground's: the height where the two are even, halved in on.
        double lo = -2, hi = 30;
        for (int it = 0; it < 16; it++) {
            const double z = 0.5 * (lo + hi);
            double at_z = 0;
            for (int st = 0; st < S; st++) {
                const double t = land_k[std::size_t(b) * S + st] - lapse * z;
                at_z += t < 273.15 ? snowy * out.rain[b] * RAIN_MM_YR * days / 365.25 : -DEGREE_DAY_MM * (t - 273.15) * days;
            }
            (at_z > 0 ? hi : lo) = z;
        }
        out.snow_line_km[b] = float(hi);
    }
    return out;
}

ClimateBands ice_age_climate(ClimateInput in, const ClimateBands &today)
{
    const double now_k = in.mean_k;
    in.mean_k = now_k - ICE_AGE_COOLING_K;
    ClimateBands cold = run_climate(in);
    if (!cold.snowball || today.snowball)
        return cold;
    // Past its edge ice whitens the world until all of it freezes, and a frozen
    // world doesn't thaw between one ice age and the next: these stopped short.
    double stands = 0, tips = ICE_AGE_COOLING_K;
    cold = today;
    for (int k = 0; k < 5; k++) {
        const double by = 0.5 * (stands + tips);
        in.mean_k = now_k - by;
        ClimateBands tried = run_climate(in);
        if (tried.snowball)
            tips = by;
        else
            stands = by, cold = std::move(tried);
    }
    return cold;
}

namespace {

constexpr double AIR_GROUND = 20;     // W m^-2 K^-1, turbulence and infrared between ground and air

}   // namespace

std::vector<std::array<Edge, 4>> cell_edges(int n, std::size_t &corners)
{
    std::map<std::array<int, 3>, uint32_t> seen;
    auto corner = [&](const Vec3 &p) {   // one number for a corner, whichever cell or face asks
        return seen.emplace(std::array<int, 3>{int(std::lround(p.x * 1e5)), int(std::lround(p.y * 1e5)), int(std::lround(p.z * 1e5))}, uint32_t(seen.size())).first->second;
    };
    auto dot = [](const Vec3 &a, const Vec3 &b) { return a.x * b.x + a.y * b.y + a.z * b.z; };
    auto angle = [&](const Vec3 &a, const Vec3 &b) { return std::acos(std::clamp(dot(a, b), -1.0, 1.0)); };
    std::vector<std::array<Edge, 4>> out(std::size_t(6) * n * n);
    std::size_t t = 0;
    for (int f = 0; f < 6; f++)
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++, t++) {
                const Vec3 c = cube_texel_direction(f, i, j, n);
                Vec3 p[4];
                for (int k = 0; k < 4; k++) {
                    const int di = k == 1 || k == 2, dj = k >= 2;
                    p[k] = cube_direction({f, 2.0 * (i + di) / n - 1, 2.0 * (j + dj) / n - 1});
                }
                const Vec3 u{p[1].x - p[0].x, p[1].y - p[0].y, p[1].z - p[0].z}, v{p[2].x - p[1].x, p[2].y - p[1].y, p[2].z - p[1].z};
                const Vec3 turn{u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x};
                if (dot(turn, c) < 0)
                    std::swap(p[1], p[3]);
                for (int k = 0; k < 4; k++) {
                    const Vec3 &a = p[k], &b = p[(k + 1) % 4];
                    Vec3 m{a.x + b.x, a.y + b.y, a.z + b.z};
                    const double l = std::sqrt(dot(m, m));
                    m = {m.x / l, m.y / l, m.z / l};
                    const double along = 2 * dot(m, c);   // the centre, mirrored in the edge's middle
                    const FacePoint q = cube_face_point({along * m.x - c.x, along * m.y - c.y, along * m.z - c.z});
                    auto at = [&](double x) { return std::clamp(int((x + 1) / 2 * n), 0, n - 1); };
                    const int ni = at(q.a), nj = at(q.b);
                    const Vec3 o = cube_texel_direction(q.face, ni, nj, n);
                    const Vec3 across{o.x - c.x, o.y - c.y, o.z - c.z}, along_{b.x - a.x, b.y - a.y, b.z - a.z};
                    const double cosine = dot(across, along_) / std::sqrt(dot(across, across) * dot(along_, along_));
                    const double sine = std::sqrt(1 - cosine * cosine);
                    out[t][std::size_t(k)] = {uint32_t((q.face * n + nj) * n + ni), corner(a), corner(b),
                                              angle(a, b) / angle(c, o) / sine, cosine / sine, latitude(a), latitude(b), dot(along_, {m.z, 0, -m.x}) / std::max(std::hypot(m.x, m.z), 1e-9),
                                              {along_.y * m.z - along_.z * m.y, along_.z * m.x - along_.x * m.z, along_.x * m.y - along_.y * m.x}};
                }
            }
    corners = seen.size();
    return out;
}

namespace {

// A flow that turns with the ground: drag lap(psi) + beta dpsi/dx = twist, psi
// held at nothing where `still`. `spin` is twice the rotation, `twist` summed
// over each cell. Planetary waves carry psi west, so it piles up there.
void turning_flow(const std::vector<std::array<Edge, 4>> &edges, double spin, double drag, const std::vector<double> &twist,
                  const std::vector<bool> &still, std::vector<double> &psi)
{
    const std::size_t cells = edges.size();
    std::vector<double> held(cells, 0.0);
    std::vector<std::array<double, 4>> pull(cells);
    for (std::size_t t = 0; t < cells; t++)
        for (std::size_t k = 0; k < 4; k++) {
            const Edge &e = edges[t][k];
            const double west = spin * (std::sin(e.lat_b) - std::sin(e.lat_a));   // the way in, for a wave going west
            pull[t][k] = drag * e.conduct + std::max(west, 0.0);
            held[t] += drag * e.conduct + std::max(-west, 0.0);
        }
    for (int it = 0; it < 3000; it++) {
        double worst = 0, most = 1e-9;
        for (std::size_t t = 0; t < cells; t++) {
            if (still[t])
                continue;
            double v = -twist[t];
            for (std::size_t k = 0; k < 4; k++)
                v += pull[t][k] * psi[edges[t][k].to];
            v /= held[t];
            worst = std::max(worst, std::abs(v - psi[t])), most = std::max(most, std::abs(v));
            psi[t] = v;
        }
        if (worst < 1e-4 * most)
            break;
    }
}

// The seas' currents, m^3/s out of each cell across its edges. The winds' twist
// drives them, the turning ground piles them against the western shores, drag
// on the bottom holds them (Stommel 1948): r lap(psi) + beta dpsi/dx =
// curl(stress) / rho, with psi nothing at a coast, so none crosses one and none
// piles up. `wind` is the eastward wind near the ground, m/s, by latitude in degrees.
template <class Wind>
std::vector<std::array<double, 4>> sea_currents(const std::vector<std::array<Edge, 4>> &edges, std::size_t corners,
                                                const std::vector<double> &area, const std::vector<double> &lat,
                                                const std::vector<double> &land, double rotation_h, double bar, double radius_km, Wind wind)
{
    constexpr double BOTTOM = 3e-6;              // the drag, a second (Stommel's was 1e-6 to 1e-5)
    constexpr double AIR_BAR = 1.2, GRIP = 1.3e-3, WATER = 1025;   // kg/m^3 a bar; the sea's drag coefficient (Large and Pond 1981)
    const std::size_t cells = edges.size();
    const double R = radius_km * 1000, spin = 4 * PI / (std::max(std::abs(rotation_h), 1.0) * 3600);
    // Gusts and storms drag too: the wind's own speed is taken beside 6 m/s of them.
    auto stress = [&](double la) { const double u = wind(la * 180 / PI); return AIR_BAR * bar * GRIP * std::hypot(u, 6.0) * u; };
    std::vector<double> psi(cells, 0.0), twist(cells);
    std::vector<bool> still(cells);
    for (std::size_t t = 0; t < cells; t++) {
        const double h = 0.02, c = std::max(std::cos(lat[t]), 0.05);
        twist[t] = -(stress(lat[t] + h) * std::cos(lat[t] + h) - stress(lat[t] - h) * std::cos(lat[t] - h)) / (2 * h * R * c) / WATER * area[t] * R * R;
        still[t] = land[t] > 0.5;
    }
    turning_flow(edges, spin, BOTTOM, twist, still, psi);
    std::vector<double> corner(corners, 0.0), met(corners, 0.0);
    std::vector<bool> coast(corners, false);
    for (std::size_t t = 0; t < cells; t++)
        for (const Edge &e : edges[t]) {
            corner[e.a] += psi[t], met[e.a] += 1;
            if (land[t] > 0.5)
                coast[e.a] = true;
        }
    for (std::size_t c = 0; c < corners; c++)
        corner[c] = coast[c] ? 0 : corner[c] / met[c];
    std::vector<std::array<double, 4>> out(cells);
    for (std::size_t t = 0; t < cells; t++)
        for (std::size_t k = 0; k < 4; k++)
            out[t][k] = corner[edges[t][k].a] - corner[edges[t][k].b];   // north of high psi's east side
    return out;
}

}   // namespace

ClimateMap run_climate_map(const ClimateInput &in, const ClimateBands &bands, const std::vector<float> &land, int n,
                           double radius_km)
{
    const int S = CLIMATE_STEPS, N = CLIMATE_BANDS;
    const std::size_t cells = std::size_t(6) * n * n;
    const double eps = in.obliquity_deg * PI / 180, dt = std::max(in.year_days, 1.0) * 86400.0 / S;
    const double bar = std::max(in.atmosphere_bar, 0.0);
    const double A = SOLAR * in.insolation / 4 * (1 - ALBEDO_REF) - B_OLR * in.mean_k;
    const double air_c = C_COLUMN * std::max(bar, 1e-3) * 9.81 / std::max(in.gravity, 0.01), trade = AIR_GROUND * std::min(1.0, std::sqrt(bar));
    // The bands' diffusion is of the ground's temperature; here heat has first to
    // get into the air. Between equator and pole (the sphere's P2, -6) that
    // costs 1 + 6 D / trade.
    const double wanted = D_EARTH * std::pow(in.hadley_deg / 30, 2) * std::sqrt(bar);
    const double D = wanted / std::max(1 - 6 * wanted / std::max(trade, 1e-6), 0.2);
    // A value by latitude, between bands.
    auto between = [&](const auto &v, double lat, int stride, int at) {
        const double x = std::clamp((lat / PI + 0.5) * N - 0.5, 0.0, N - 1.0);
        const int b = std::min(int(x), N - 2);
        const double a0 = v[std::size_t(b) * stride + at], a1 = v[std::size_t(b + 1) * stride + at];
        return a0 + (a1 - a0) * (x - b);
    };

    // The wind's flow across an edge is the difference of a stream function of
    // latitude at its ends, so no air piles up anywhere, to rounding.
    constexpr int FINE = 720;
    std::vector<double> stream(FINE + 1, 0.0);
    double eq = 0, po = 0;
    for (int b = 0; b < N; b++) {
        const double l = std::abs(band_lat_deg(b));
        eq += l < 10 ? bands.t_mean[std::size_t(b)] / 10 : 0, po += l > 80 ? bands.t_mean[std::size_t(b)] / 10 : 0;
    }
    const double contrast = std::clamp((eq - po) / 57, 0.3, 2.0);
    for (int k = 0; k < FINE; k++)
        stream[std::size_t(k) + 1] = stream[std::size_t(k)] + NEAR_GROUND * steering_wind(-90 + 180.0 * (k + 0.5) / FINE, in.hadley_deg, contrast) * PI / FINE;
    auto flow = [&](double lat) {
        const double x = std::clamp((lat / PI + 0.5) * FINE, 0.0, double(FINE));
        const int k = std::min(int(x), FINE - 1);
        return stream[std::size_t(k)] + (stream[std::size_t(k) + 1] - stream[std::size_t(k)]) * (x - k);
    };

    std::size_t corners = 0;
    const std::vector<std::array<Edge, 4>> edges = cell_edges(n, corners);
    std::vector<double> area(cells), lat(cells), l(cells), ground(cells), cloud(cells), cap(cells), year_k(cells), back(cells * S), whiter(cells * S);   // what goes back, and how much more were the sea all ice
    std::vector<std::array<double, 4>> in_from(cells);   // W m^-2 K^-1 from each neighbour
    std::vector<double> sum_in(cells), tg(cells), ta(cells), sun(cells * S), height(cells * S);
    std::vector<double> at_corner(corners), round(corners, 0.0);
    double sea = 0;
    std::size_t t = 0;
    for (int f = 0; f < 6; f++)
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++, t++) {
                area[t] = cube_texel_solid_angle(i, j, n);
                lat[t] = latitude(cube_texel_direction(f, i, j, n));
                l[t] = std::clamp(double(land[t]), 0.0, 1.0);
                sea += area[t] * (1 - l[t]) / (4 * PI);
                year_k[t] = between(bands.t_mean, lat[t], 1, 0);
                cloud[t] = between(bands.cloud, lat[t], 1, 0);
                tg[t] = ta[t] = between(bands.t_k, lat[t], S, S - 1);
                sum_in[t] = 0;
                for (int k = 0; k < 4; k++) {
                    const Edge &e = edges[t][std::size_t(k)];
                    round[e.a] += 1;
                    const double out = air_c / (radius_km * 1000) * (flow(e.lat_b) - flow(e.lat_a));   // eastward wind, out of the cell
                    in_from[t][std::size_t(k)] = (D * e.conduct + std::max(-out, 0.0)) / area[t];
                    sum_in[t] += in_from[t][std::size_t(k)];
                }
                for (int s = 0; s < S; s++) {
                    const double delta = std::asin(std::sin(eps) * std::sin(2 * PI * (s + 0.5) / S));
                    sun[t * S + std::size_t(s)] = SOLAR * in.insolation * daily_sun(lat[t], delta);
                    height[t * S + std::size_t(s)] = daily_height(lat[t], delta);
                }
            }
    const double snowy = smooth01(sea / SNOWY_SEA);
    // The currents' heat. Half their water turns over below the surface's warmth.
    constexpr double SURFACE = 0.5, SEA_HEAT = 4.1e6;   // J m^-3 K^-1
    const auto currents = sea_currents(edges, corners, area, lat, l, in.rotation_h, bar, radius_km,
                                       [&](double la) { return NEAR_GROUND * steering_wind(la, in.hadley_deg, contrast); });
    std::vector<std::array<double, 4>> drift(cells);   // W m^-2 K^-1 from each neighbour
    std::vector<double> sum_drift(cells, 0.0), had(cells);
    for (t = 0; t < cells; t++)
        for (std::size_t k = 0; k < 4; k++) {
            drift[t][k] = SURFACE * SEA_HEAT * std::max(-currents[t][k], 0.0) / (area[t] * radius_km * radius_km * 1e6);
            sum_drift[t] += drift[t][k];
        }

    ClimateMap out;
    out.n = n;
    out.t_k.assign(cells * S, 0.0f);
    out.t_mean.assign(cells, 0.0f), out.t_warm.assign(cells, 0.0f), out.t_cold.assign(cells, 0.0f), out.ice.assign(cells, 0.0f), out.snow_net.assign(cells, 0.0f), out.sea_ice.assign(cells, 0.0f);
    std::vector<double> last(cells, 1e9), mean(cells), ice(cells), free_(cells), rhs(cells);
    const double part = std::min(in.year_days / 365.25, 1.0);
    const int most_years = std::min(int(MAX_YEARS / std::max(part, 1e-3)), 300);   // it starts from the bands' settled answer
    double over = 1.4;   // how far past its balance each sweep moves a cell
    for (int year = 0; year < most_years; year++) {
        std::fill(mean.begin(), mean.end(), 0.0);
        for (t = 0; t < cells; t++) {
            const double il = snowy * land_ice_share(year_k[t]);
            ice[t] = l[t] * il;
            for (std::size_t s = 0; s < std::size_t(S); s++) {
                const double mu = height[t * S + s];
                const double open = sea_albedo(0, cloud[t], mu, year_k[t]);
                back[t * S + s] = l[t] * land_albedo(il, cloud[t], mu, year_k[t]) + (1 - l[t]) * open;
                whiter[t * S + s] = (1 - l[t]) * (sea_albedo(1, cloud[t], mu, year_k[t]) - open);
            }
        }
        for (int s = 0; s < S; s++) {
            for (t = 0; t < cells; t++) {
                const std::size_t now = t * S + std::size_t(s);
                const double iced = sea_ice_share(tg[t]);
                cap[t] = l[t] * C_GROUND + (1 - l[t]) * water_heat(iced);
                ice[t] += (1 - l[t]) * iced / S;
                const double q = sun[now] * (1 - back[now] - whiter[now] * iced) - A;
                // The ground's step, implicit, in terms of the air's: tg = (r + trade ta) / den.
                const double den = cap[t] / dt + B_OLR + trade + sum_drift[t], r = cap[t] / dt * tg[t] + q;
                had[t] = r / den, free_[t] = trade / den;
                rhs[t] = air_c / dt * ta[t];
            }
            // The air's: successive over-relaxation.
            double least = 1e300;
            for (int it = 0; it < 200; it++) {
                double worst = 0;
                std::fill(at_corner.begin(), at_corner.end(), 0.0);
                for (t = 0; t < cells; t++)
                    for (const Edge &e : edges[t])
                        at_corner[e.a] += ta[t] / round[e.a];
                for (t = 0; t < cells; t++) {
                    ground[t] = had[t];
                    for (std::size_t k = 0; k < 4 && sum_drift[t] > 0; k++)
                        ground[t] += drift[t][k] * free_[t] / std::max(trade, 1e-9) * tg[edges[t][k].to];
                    double v = rhs[t] + trade * ground[t];
                    for (std::size_t k = 0; k < 4; k++) {
                        const Edge &e = edges[t][k];
                        v += in_from[t][k] * ta[e.to] - D * e.skew * (at_corner[e.b] - at_corner[e.a]) / area[t];
                    }
                    v /= air_c / dt + trade * (1 - free_[t]) + sum_in[t];
                    const double change = over * (v - ta[t]);
                    ta[t] += change;
                    tg[t] = ground[t] + free_[t] * ta[t];
                    worst = std::max(worst, std::abs(change));
                }
                if (worst < 2e-3)
                    break;
                // Overshooting hastens mixing but not a wind's one-way carrying,
                // which under thick air can make each sweep worse than the last.
                least = std::min(least, worst);
                if (!(worst < 2 * least))
                    over = 1;
            }
            for (t = 0; t < cells; t++) {
                tg[t] = ground[t] + free_[t] * ta[t];
                out.t_k[t * S + std::size_t(s)] = float(tg[t]);
                mean[t] += tg[t] / S;
            }
        }
        double worst = 0;
        for (t = 0; t < cells; t++)
            worst = std::max(worst, std::abs(mean[t] - last[t]));
        last = year_k = mean;
        out.years = year + 1;
        if (worst < 0.05 * part)
            break;
    }
    const double up_k = colder_up_k(in);
    for (t = 0; t < cells; t++) {
        const auto first = out.t_k.begin() + std::ptrdiff_t(t * S);
        out.t_mean[t] = float(mean[t]), out.ice[t] = float(ice[t]);
        out.t_warm[t] = *std::max_element(first, first + S), out.t_cold[t] = *std::min_element(first, first + S);
        out.global_mean_k += area[t] * mean[t] / (4 * PI);
        const double snowfall = snowy * between(bands.rain, lat[t], 1, 0) * RAIN_MM_YR * dt / (365.25 * 86400), days = dt / 86400;
        double net = 0;
        for (auto k = first; k != first + S; ++k) {
            out.sea_ice[t] += float(sea_ice_share(*k) / S);
            net += *k - up_k < 273.15 ? snowfall : -DEGREE_DAY_MM * (*k - up_k - 273.15) * days;
        }
        out.snow_net[t] = float(net);
    }
    // Where to draw one edge for the whole year: round as much sea as is frozen on average.
    std::vector<std::size_t> icy;
    double frozen_area = 0, inside = 0;
    for (t = 0; t < cells; t++)
        if (out.sea_ice[t] > 0 && l[t] < 1)
            icy.push_back(t), frozen_area += area[t] * (1 - l[t]) * out.sea_ice[t];
    std::sort(icy.begin(), icy.end(), [&](std::size_t a, std::size_t b) { return out.sea_ice[a] > out.sea_ice[b]; });
    for (std::size_t k = 0; k < icy.size() && inside < frozen_area; k++) {
        inside += area[icy[k]] * (1 - l[icy[k]]);
        out.ice_edge = out.sea_ice[icy[k]];
    }
    // Sea frozen all year lies inside it, on a snowball too, by more than the
    // eddies' fraying takes (rock_surface.comp: ~2 K, 0.12, and half its ramp, 0.1).
    out.ice_edge = std::min(out.ice_edge, 0.75);
    return out;
}

bool sea_frozen(const ClimateMap &map, const std::vector<float> &land)
{
    double open = 0, sea = 0;
    std::size_t t = 0;
    for (int f = 0; f < 6; f++)
        for (int j = 0; j < map.n; j++)
            for (int i = 0; i < map.n; i++, t++) {
                const double w = cube_texel_solid_angle(i, j, map.n) * (1 - land[t]);
                sea += w, open += map.sea_ice[t] < 0.5f ? w : 0;
            }
    return sea > 0 && open < ICE_RUNS_AWAY * sea;
}

ClimateBands with_map_snow(ClimateBands bands, const ClimateMap &map, const std::vector<float> &land)
{
    std::vector<double> sum(CLIMATE_BANDS, 0.0), all(CLIMATE_BANDS, 0.0);
    std::size_t t = 0;
    for (int f = 0; f < 6; f++)
        for (int j = 0; j < map.n; j++)
            for (int i = 0; i < map.n; i++, t++) {
                const auto b = std::size_t(climate_band(cube_texel_direction(f, i, j, map.n).y));
                const double w = cube_texel_solid_angle(i, j, map.n) * land[t];
                sum[b] += w * map.snow_net[t], all[b] += w;
            }
    for (std::size_t b = 0; b < sum.size(); b++)
        if (all[b] > 0)
            bands.snow_net[b] = float(sum[b] / all[b]);
    return bands;
}

RainMap run_rain_map(const ClimateInput &in, const ClimateBands &bands, const ClimateMap &heat, const std::vector<float> &land,
                     const std::vector<float> &height_km, int n, double radius_km)
{
    constexpr double DAY = 86400;
    constexpr double SEA_MM_DAY = 3.5;       // evaporation from the open sea at 288 K (Earth's mean ~3.3)
    constexpr double LAND_MM_DAY = 3.5;      // what wet ground and plants could give at 288 K, over the year
    constexpr double CAUGHT = 0.5;           // of what a range lifts and chills, how much falls there (Smith and Barstad 2004)
    constexpr double WEATHER = 0.15;         // how a column's fullness varies from day to day
    constexpr double SCALE_KM = 2.2;         // vapour thins by e in this height
    constexpr double MIX_M2_S = 2e6, STORM_M2_S = 2e6;   // eddies' mixing of vapour, and how much more the storm tracks'
    constexpr double PRESSURE = 20;          // m2/s2 a K: what a warm column 2.5 km deep takes off the pressure under it, over the density, half made good by the air above (after Lindzen and Nigam 1987)
    constexpr double FULL_A = 11.4, FULL_R = 0.522;
    constexpr double DRAG = 1 / (0.25 * DAY);   // a second: the ground's hold on the wind
    constexpr double BROAD_KM = 700;         // the e-folding reach of the pressure under warm air
    constexpr double TRADES_MS = 1.5;          // toward the belt, at their strongest, over the depth that holds the vapour
    const int S = CLIMATE_STEPS;
    const std::size_t cells = std::size_t(6) * n * n;
    const double R = radius_km * 1000, H = in.hadley_deg, dT = bands.global_mean_k - EARTH_K;
    double eq = 0, po = 0;
    for (int b = 0; b < CLIMATE_BANDS; b++) {
        const double a = std::abs(band_lat_deg(b));
        eq += a < 10 ? bands.t_mean[std::size_t(b)] / 10 : 0, po += a > 80 ? bands.t_mean[std::size_t(b)] / 10 : 0;
    }
    const double contrast = std::clamp((eq - po) / 57, 0.3, 2.0);
    std::size_t corners = 0;
    const auto edges = cell_edges(n, corners);
    std::vector<double> area(cells), lat(cells);
    std::size_t t = 0;
    for (int f = 0; f < 6; f++)
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++, t++)
                area[t] = cube_texel_solid_angle(i, j, n), lat[t] = latitude(cube_texel_direction(f, i, j, n)) * 180 / PI;

    std::vector<double> round_it(corners), met(corners, 0.0);
    for (const auto &c : edges)
        for (const Edge &e : c)
            met[e.a] += 1;
    const double spin = 4 * PI / (std::max(std::abs(in.rotation_h), 1.0) * 3600);
    auto coriolis = [&](double lat_deg) { return spin * std::sin(lat_deg * PI / 180); };

    std::vector<double> twist(cells);
    std::vector<std::vector<double>> turned(RAIN_SEASONS, std::vector<double>(cells, 0.0));   // kept: the next pass starts from it
    const std::vector<bool> still(cells, false);
    RainMap out;
    out.n = n;
    out.rain.assign(cells, 0.0f), out.seasons.assign(cells * RAIN_SEASONS, 0.0f);
    std::vector<double> w(cells, 20.0), fall(cells), lift(cells), away(cells), damp(cells), off(cells), broad(cells);
    std::vector<std::array<double, 4>> from(cells), rises(cells), left(cells);
    // Land gives back what the year's rain leaves in its soil, when it is warm
    // enough to (Budyko 1974's curve of rain against demand). So the year is
    // run through until the ground's share and the rain agree.
    std::vector<double> year(cells, 1.5), thirst(cells), gives(cells);   // mm a day
    for (int pass = 0; pass < 4; pass++) {
        std::fill(out.rain.begin(), out.rain.end(), 0.0f);
        std::vector<double> next(cells, 0.0);
        for (int q = 0; q < RAIN_SEASONS; q++) {
            std::vector<float> coarse(heat.t_mean.size());
            for (std::size_t c = 0; c < coarse.size(); c++) {
                double s = 0;
                for (int k = 0; k < S / RAIN_SEASONS; k++)
                    s += heat.t_k[c * S + std::size_t(q * (S / RAIN_SEASONS) + k)];
                coarse[c] = float(s / (S / RAIN_SEASONS));
            }
            const std::vector<float> tk = heat.n == n ? coarse : upsample_faces(coarse, heat.n, n);
            // Warmer or colder than its latitude: what the monsoon blows along.
            double band_t[CLIMATE_BANDS] = {}, band_w[CLIMATE_BANDS] = {};
            for (t = 0; t < cells; t++) {
                const double x = std::clamp((lat[t] + 90) / 180 * CLIMATE_BANDS - 0.5, 0.0, CLIMATE_BANDS - 1.001);
                for (int k = 0; k < 2; k++)
                    band_t[int(x) + k] += area[t] * tk[t] * (k ? x - int(x) : 1 - x + int(x)), band_w[int(x) + k] += area[t] * (k ? x - int(x) : 1 - x + int(x));
            }
            for (t = 0; t < cells; t++) {
                const double x = std::clamp((lat[t] + 90) / 180 * CLIMATE_BANDS - 0.5, 0.0, CLIMATE_BANDS - 1.001);
                const int b = int(x);
                const double a0 = band_t[b] / std::max(band_w[b], 1e-9), a1 = band_t[b + 1] / std::max(band_w[b + 1], 1e-9);
                off[t] = tk[t] - (a0 + (a1 - a0) * (x - b));
            }
            // The air's pressure answers warmth spread over some 1000 km, not the step at a coast.
            broad = off;
            for (int it = 0; it < 60; it++)
                for (t = 0; t < cells; t++) {
                    double v = off[t], d = 1;
                    for (std::size_t k = 0; k < 4; k++) {
                        const double c = std::pow(BROAD_KM / radius_km, 2) * edges[t][k].conduct / area[t];
                        v += c * broad[edges[t][k].to], d += c;
                    }
                    broad[t] += 1.6 * (v / d - broad[t]);
                }
            // Air drawn in toward warmth turns with the ground, and planetary
            // waves take that turning west: poleward winds under rising air,
            // equatorward ones under sinking (Gill 1980; Rodwell and Hoskins 2001).
            for (t = 0; t < cells; t++) {
                twist[t] = 0;
                for (const Edge &e : edges[t]) {
                    const double f = coriolis(0.5 * (e.lat_a + e.lat_b) * 180 / PI);
                    twist[t] += f * PRESSURE * DRAG / (DRAG * DRAG + f * f) * (broad[e.to] - broad[t]) * e.conduct;
                }
            }
            turning_flow(edges, spin, DRAG, twist, still, turned[std::size_t(q)]);
            std::fill(round_it.begin(), round_it.end(), 0.0);
            for (t = 0; t < cells; t++)
                for (const Edge &e : edges[t])
                    round_it[e.a] += turned[std::size_t(q)][t] / met[e.a];
            // The rain belt follows the sun, a third of its way and some six weeks late.
            const double sun = std::asin(std::sin(in.obliquity_deg * PI / 180) * std::sin(2 * PI * ((q + 0.5) / RAIN_SEASONS - 0.12))) * 180 / PI;
            const double shift = std::clamp(0.35 * sun, -0.6 * H, 0.6 * H);
            for (t = 0; t < cells; t++) {
                damp[t] = lift[t] = away[t] = 0;
                double gather = 0;
                for (std::size_t k = 0; k < 4; k++) {
                    const Edge &e = edges[t][k];
                    const double la = e.lat_a * 180 / PI, lb = e.lat_b * 180 / PI, mid = 0.5 * (la + lb);
                    const double x = std::clamp((mid - shift) / H, -1.0, 1.0);
                    const double northward = -TRADES_MS * std::sin(PI * x);   // north on the south side of the belt, south on its north
                    // Across an edge from a to b, anticlockwise: outward is to its
                    // right, so eastward wind crosses its rise in latitude and
                    // northward wind its run to the west.
                    const double rise = e.lat_b - e.lat_a;
                    double u = NEAR_GROUND * steering_wind(mid - shift, H, contrast) * rise + northward * -e.run;   // m/s times radians
                    // Pressure, spin and drag in balance: in toward the warmth across
                    // the isobars, and round it along them.
                    const double f = coriolis(mid);
                    u += PRESSURE * DRAG / (DRAG * DRAG + f * f) * (broad[e.to] - broad[t]) * e.conduct / R;
                    u += (round_it[e.b] - round_it[e.a]) / R;
                    gather -= u;
                    const double mix = (MIX_M2_S + STORM_M2_S * contrast * std::exp(-std::pow((std::abs(mid - shift) - 1.5 * H) / (0.6 * H), 2))) * e.conduct / R;
                    // Only the air over the higher of the two passes between them.
                    const double over = std::exp(-std::max(height_km[t], height_km[e.to]) / SCALE_KM);
                    from[t][k] = (std::max(-u, 0.0) + mix) / (R * area[t]) * DAY * over / std::exp(-height_km[e.to] / SCALE_KM);   // a day
                    away[t] += (std::max(u, 0.0) + mix) / (R * area[t]) * DAY * over / std::exp(-height_km[t] / SCALE_KM);
                    // Wind climbing into the cell drops what the lift chills out of it.
                    const double climb = std::max(double(height_km[t]) - height_km[e.to], 0.0);
                    rises[t][k] = std::max(-u, 0.0) / (R * area[t]) * DAY * over / std::exp(-height_km[e.to] / SCALE_KM), left[t][k] = std::exp(-climb / SCALE_KM);
                }
                // Rising air: the belts', and where the wind gathers; sinking where it spreads.
                const double gathered = gather / (R * area[t]) * DAY;   // a day
                const double belt = rain_shape(lat[t] - shift, H, dT);
                fall[t] = std::clamp(belt + 2.5 * gathered, 0.25, 3.0);
                const double most = 25 * std::exp(0.062 * (tk[t] - EARTH_K)) * std::exp(-height_km[t] / SCALE_KM);   // mm the air can hold
                damp[t] = std::max(most, 0.02);
            }
            // What falls, mm a day, and its slope: little until the column is
            // half full, then steeply more (Bretherton, Peters and Back 2004's fit
            // over the tropical oceans), in proportion to what the air there can hold and how it rises.
            auto falls = [&](std::size_t c, double v, double &slope) {
                const double most = damp[c], full = std::min(v / most, 1.15);
                const double r = most / 60 * fall[c] * std::exp(FULL_A * (full - FULL_R)), climb = lift[c] * std::min(v / most, 1.0);
                slope = r * FULL_A / most + climb;
                return r + climb * v;
            };
            for (t = 0; t < cells; t++) {
                const double warm = smooth01((tk[t] - 268) / 15), could = LAND_MM_DAY * evaporative_demand(tk[t]) * warm;
                next[t] += could / RAIN_SEASONS;
                const double dry = thirst[t] / std::max(year[t], 1e-3);   // demand over rain, the year's
                const double share = pass == 0 ? 0.6 : std::sqrt(dry * std::tanh(1 / std::max(dry, 1e-3)) * (1 - std::exp(-dry)));
                gives[t] = land[t] * (pass == 0 ? share * could : share * year[t] * could / std::max(thirst[t], 1e-3));
            }
            // Air climbing into a cell loses what it can no longer hold, had it
            // been as full as its neighbour's is, give or take a day's weather.
            auto wrung = [&](std::size_t c) {
                double s = 0;
                for (std::size_t k = 0; k < 4; k++)
                    if (left[c][k] < 0.999) {
                        const std::size_t o = edges[c][k].to;
                        const double full = std::min(w[o] / damp[o], 1.0);
                        auto over_full = [&](double hold) { return WEATHER * std::log1p(std::exp((full - hold) / WEATHER)); };
                        s += CAUGHT * rises[c][k] * damp[o] * (over_full(left[c][k]) - over_full(1.0));
                    }
                return s;
            };
            // Steady vapour: in from the neighbours and the ground, out by wind and rain.
            for (int it = 0; it < 500; it++) {
                double worst = 0;
                for (t = 0; t < cells; t++) {
                    const double evap = (1 - land[t]) * SEA_MM_DAY * evaporative_demand(tk[t]) * (1 - smooth01((271 - tk[t]) / 8)) / 0.3;   // times how far from full the air is
                    double slope, in_ = evap + gives[t] * std::clamp((1 - w[t] / damp[t]) / 0.3, 0.0, 1.0);
                    const double drop = falls(t, w[t], slope) + wrung(t);
                    for (std::size_t k = 0; k < 4; k++)
                        in_ += from[t][k] * w[edges[t][k].to];
                    const double v = std::clamp((in_ - drop + slope * w[t]) / (away[t] + evap / damp[t] + slope), 0.0, 1.2 * damp[t]);
                    worst = std::max(worst, std::abs(v - w[t]) / damp[t]);
                    w[t] = v;
                }
                if (worst < 5e-4)
                    break;
            }
            for (t = 0; t < cells; t++) {
                double slope;
                const double r = falls(t, w[t], slope) + wrung(t);
                out.seasons[t * RAIN_SEASONS + std::size_t(q)] = float(r);
                out.rain[t] += float(r / RAIN_SEASONS);
            }
        }
        for (t = 0; t < cells; t++)
            year[t] = pass == 0 ? out.rain[t] : 0.5 * (year[t] + out.rain[t]), thirst[t] = next[t];
    }
    // The pattern is this map's; the world's total stays what its energy allows.
    double here = 0, wanted = 0, whole = 0;
    for (t = 0; t < cells; t++)
        here += area[t] * out.rain[t];
    for (int b = 0; b < CLIMATE_BANDS; b++) {
        const double c = std::cos(band_lat_deg(b) * PI / 180);
        wanted += c * bands.rain[std::size_t(b)], whole += c;
    }
    const float scale = float(here > 0 ? wanted / whole * 4 * PI / here : 0);
    for (float &v : out.rain)
        v *= scale;
    for (float &v : out.seasons)
        v *= scale;
    return out;
}

}   // namespace ecumene::rock
