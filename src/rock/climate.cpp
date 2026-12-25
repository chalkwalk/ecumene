#include "rock/climate.hpp"

#include <algorithm>
#include <cmath>

namespace ecumene::rock {

namespace {

constexpr double PI = 3.14159265358979323846;
constexpr double SOLAR = 1361;            // W m^-2 at Earth
constexpr double B_OLR = 2.1;             // W m^-2 K^-1 (North, Cahalan and Coakley 1981)
constexpr double D_EARTH = 0.35;          // W m^-2 K^-1, meridional diffusion (ibid., D/B ~0.2-0.3)
constexpr double C_LAND = 0.5e7;          // J m^-2 K^-1
constexpr double C_SEA = 2.1e8;           // a 50 m mixed layer
constexpr double EXCHANGE = 6;            // W m^-2 K^-1, land and sea of one band trading heat
constexpr double ALBEDO_REF = 0.3;        // where the greenhouse is set
constexpr double ALBEDO_LAND = 0.25, ALBEDO_SEA = 0.08, ALBEDO_ICE = 0.6;
constexpr double CLOUD_ALBEDO = 0.34, CLOUD_SHARE = 0.5;   // Earth at 288 K
constexpr double ALBEDO_P2 = 0.08;        // the low sun's extra reflection toward the poles (North 1975's a2)
constexpr double ICE_K = 263, ICE_SPAN_K = 10;   // ice half-way at -10 C (North 1975's ice line)
constexpr double SNOWY_SEA = 0.3;         // with less of the world sea than this, too little snow falls to whiten the land
constexpr int MAX_YEARS = 60;
constexpr double EARTH_K = 288;
constexpr double RAIN_MM_YR = 2000;       // rain's unit: the equator's, about 2 m a year on Earth
constexpr double DEGREE_DAY_MM = 8;       // snow melted a day per K above freezing
constexpr double TAU0_PA = 50e3;          // a plastic ice sheet's yield stress (Nye 1951; Paterson 1994)
constexpr double RHO_ICE = 917;

double smooth01(double x)
{
    x = std::clamp(x, 0.0, 1.0);
    return x * x * (3 - 2 * x);
}

double ice_share(double t) { return smooth01((ICE_K + 0.5 * ICE_SPAN_K - t) / ICE_SPAN_K); }

// The daily mean sunlight at latitude phi when the sun stands at declination
// delta, as a share of the solar constant (Berger 1978).
double daily_sun(double phi, double delta)
{
    const double c = std::clamp(-std::tan(phi) * std::tan(delta), -1.0, 1.0);
    const double h0 = std::acos(c);
    return (h0 * std::sin(phi) * std::sin(delta) + std::cos(phi) * std::cos(delta) * std::sin(h0)) / PI;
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
    // Sunlight through the year, per band (the sun's longitude through a circular orbit).
    std::vector<double> sun(std::size_t(N) * S);
    for (int s = 0; s < S; s++) {
        const double delta = std::asin(std::sin(eps) * std::sin(2 * PI * (s + 0.5) / S));
        for (int b = 0; b < N; b++)
            sun[std::size_t(b) * S + s] = SOLAR * in.insolation * daily_sun(phi[b], delta);
    }
    // The greenhouse: A set so a world of the reference albedo sits at mean_k.
    const double A = SOLAR * in.insolation / 4 * (1 - ALBEDO_REF) - B_OLR * in.mean_k;

    std::vector<double> tl(N, in.mean_k + 30), ts(N, in.mean_k + 30);
    std::vector<double> annual(N, 0.0), last(N, 1e9);
    ClimateBands out;
    out.t_k.assign(std::size_t(N) * S, 0.0f);
    std::vector<double> ice_sum(N), cloud(N, CLOUD_SHARE), land_k(std::size_t(N) * S);
    double global = in.mean_k;
    for (int year = 0; year < MAX_YEARS; year++) {
        {
            // Cloud follows the rain's pattern; its global share stays
            // CLOUD_SHARE (whether more cloud warms or cools is not settled).
            double mean = 0, w = 0;
            for (int b = 0; b < N; b++) {
                cloud[b] = rain_shape(band_lat_deg(b), in.hadley_deg, global - EARTH_K);
                mean += cosb[b] * cloud[b];
                w += cosb[b];
            }
            mean = std::max(mean / w, 1e-9);
            for (int b = 0; b < N; b++)
                cloud[b] = std::clamp(CLOUD_SHARE * (0.5 + 0.5 * snowy) * (0.5 + 0.5 * cloud[b] / mean), 0.1, 0.9);   // half over a dry world
        }
        std::fill(annual.begin(), annual.end(), 0.0);
        std::fill(ice_sum.begin(), ice_sum.end(), 0.0);
        for (int s = 0; s < S; s++) {
            // Each band's columns: absorbed sunlight, outgoing heat, and the
            // heat land and sea trade (implicit, a 2x2 solve per band).
            for (int b = 0; b < N; b++) {
                const double l = land[b], q = sun[std::size_t(b) * S + s];
                const double x = std::sin(phi[b]), p2 = ALBEDO_P2 * 0.5 * (3 * x * x - 1);
                auto absorbed = [&](double t, double ground, double cover) {
                    const double surf = ground + (ALBEDO_ICE - ground) * ice_share(t) * cover;
                    const double alpha = surf + CLOUD_ALBEDO * cloud[b] * (1 - surf);
                    return q * (1 - alpha) - A;
                };
                const double fl = absorbed(tl[b], ALBEDO_LAND + p2, snowy), fs = absorbed(ts[b], ALBEDO_SEA + p2, 1);
                // (C/dt + B + nu') T' - nu' T_other' = C/dt T + f
                const double kl = EXCHANGE * (1 - l), ks = EXCHANGE * l;
                const double a11 = C_LAND / dt + B_OLR + kl, a12 = -kl, r1 = C_LAND / dt * tl[b] + fl;
                const double a22 = C_SEA / dt + B_OLR + ks, a21 = -ks, r2 = C_SEA / dt * ts[b] + fs;
                const double det = a11 * a22 - a12 * a21;
                tl[b] = (r1 * a22 - a12 * r2) / det;
                ts[b] = (a11 * r2 - a21 * r1) / det;
            }
            // Heat carried poleward: implicit diffusion of the band's mean,
            // the change added to both its columns.
            std::vector<double> lo(N), di(N), up(N), rhs(N);
            for (int b = 0; b < N; b++) {
                const double C = land[b] * C_LAND + (1 - land[b]) * C_SEA;
                const double w = cosb[b] * dphi;   // the band's share of the sphere, up to a constant
                const double m = land[b] * tl[b] + (1 - land[b]) * ts[b];
                lo[b] = -coupling[b] * dphi / w;
                up[b] = -coupling[b + 1] * dphi / w;
                di[b] = C / dt - lo[b] - up[b];
                rhs[b] = C / dt * m;
            }
            std::vector<double> before(N);
            for (int b = 0; b < N; b++)
                before[b] = land[b] * tl[b] + (1 - land[b]) * ts[b];
            tridiagonal(lo, di, up, rhs);
            for (int b = 0; b < N; b++) {
                const double change = rhs[b] - before[b];
                tl[b] += change;
                ts[b] += change;
                const double m = land[b] * tl[b] + (1 - land[b]) * ts[b];
                out.t_k[std::size_t(b) * S + s] = float(m);
                land_k[std::size_t(b) * S + s] = tl[b];
                annual[b] += m / S;
                ice_sum[b] += (land[b] * snowy * ice_share(tl[b]) + (1 - land[b]) * ice_share(ts[b])) / S;
            }
        }
        double worst = 0, gsum = 0, gw = 0;
        for (int b = 0; b < N; b++) {
            gsum += cosb[b] * annual[b];
            gw += cosb[b];
        }
        global = gsum / gw;
        for (int b = 0; b < N; b++)
            worst = std::max(worst, std::abs(annual[b] - last[b]));
        std::copy(annual.begin(), annual.end(), last.begin());
        if (worst < 0.01)
            break;
    }

    out.t_mean.resize(N);
    out.t_warm.resize(N);
    out.t_cold.resize(N);
    out.ice.resize(N);
    out.rain.assign(N, 0.0f);
    out.demand.assign(N, 0.0f);
    out.snow_net.assign(N, 0.0f);
    double sum = 0, wsum = 0;
    out.snowball = true;
    for (int b = 0; b < N; b++) {
        const auto first = out.t_k.begin() + std::ptrdiff_t(b) * S;
        out.t_mean[b] = float(annual[b]);
        out.t_warm[b] = *std::max_element(first, first + S);
        out.t_cold[b] = *std::min_element(first, first + S);
        out.ice[b] = float(ice_sum[b]);
        out.snowball = out.snowball && ice_sum[b] > 0.5;
        sum += cosb[b] * annual[b];
        wsum += cosb[b];
    }
    out.global_mean_k = sum / wsum;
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
    const double days = std::max(in.year_days, 1.0) / S;
    for (int b = 0; b < N; b++) {
        out.rain[b] = float(total * rain_shape(band_lat_deg(b), in.hadley_deg, dT));
        out.demand[b] = float(evaporative_demand(annual[b]));
        // Snow on the land: what falls below freezing, less what melts above it.
        double net = 0;
        for (int st = 0; st < S; st++) {
            const double t = land_k[std::size_t(b) * S + st];
            if (t < 273.15)
                net += snowy * out.rain[b] * RAIN_MM_YR / S;
            else
                net -= DEGREE_DAY_MM * (t - 273.15) * days;
        }
        out.snow_net[b] = float(net);   // on land if there were any: a sheet's run crosses seaward bands
    }
    return out;
}

}   // namespace ecumene::rock
