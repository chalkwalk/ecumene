#include "rock/sand.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>

#include "rock/cells.hpp"
#include "rock/weather.hpp"

namespace ecumene::rock {

namespace {

constexpr double PI = 3.14159265358979323846;
constexpr double GRAIN_M = 2.5e-4;          // a dune's sand (Kok et al. 2012)
constexpr double YEAR_S = 3.156e7;
constexpr double SHEAR = 0.4 / 9.2;         // a wind 10 m up to its shear speed, over a millimetre's roughness
constexpr double EARTH_WIND_MS = 10;        // what Conditions gives Earth
// Ours: the wind over open ground, from the typical wind; trades and what
// blows out of them, m/s on Earth; how deep a cell's sand must lie before
// half of it is under it; how the ground's shape checks the wind.
constexpr double GUSTS = 0.3, TRADES_MS = 2.5, BEYOND_MS = 1.0, HALF_COVER_M = 2;
constexpr double DUNES_M = 8;               // sand gathers itself into fields about this deep (ours), and leaves the ground between bare
constexpr double WORKED_KM = 100;          // fallout blown this far, dune field and all, is sand (ours)
constexpr double STEEP_KM = 1.5;            // a rise in 100 km that lets a third of the sand up it
constexpr double WANDER_KM = 60;            // how far winds that shift through the year scatter it
constexpr double FELT_KM = 100, ROUND_KM = 500, SHELTER_KM = 1.0;
constexpr int STEPS = 30;

Vec3 cross(const Vec3 &a, const Vec3 &b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double dot(const Vec3 &a, const Vec3 &b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

}   // namespace

double sand_threshold_ms(double gravity, double air_kg_m3, double grain_kg_m3)
{
    const double starts = 0.11 * std::sqrt(grain_kg_m3 * gravity * GRAIN_M / air_kg_m3 + 3e-4 / (air_kg_m3 * GRAIN_M));
    const double keeps = 0.8 - 0.363 * (std::log10(grain_kg_m3 / air_kg_m3) - 3.34);   // Kok's Earth, Mars and thick air
    return starts * std::clamp(keeps, 0.1, 1.0);
}

SandMap run_sand(const SandInput &in)
{
    const int n = in.n;
    const std::size_t cells = std::size_t(6) * n * n;
    SandMap out;
    out.n = n;
    out.sand_m.assign(cells, 0.0f), out.cover = out.swept = out.dark = out.sand_m;
    if (!(in.air_kg_m3 > 0 && in.wind_ms > 0))
        return out;
    auto at = [](const std::vector<float> &v, std::size_t t, double otherwise) { return v.empty() ? otherwise : double(v[t]); };

    std::size_t corners = 0;
    const auto edges = cell_edges(n, corners);
    std::vector<Vec3> dir(cells);
    std::vector<double> area(cells);
    std::size_t t = 0;
    for (int f = 0; f < 6; f++)
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++, t++)
                dir[t] = cube_texel_direction(f, i, j, n), area[t] = cube_texel_solid_angle(i, j, n);

    // The ground as the wind feels it, valleys and crater rims flowed over, and
    // how it stands to the ground round it: basins are sheltered, heights swept.
    const double cell_km = in.radius_km * PI / 2 / n;
    auto blurred = [&](std::vector<double> v, double km) {   // to a Gaussian of `km`
        std::vector<double> next(cells);
        for (int it = int(std::ceil(4 * std::pow(std::min(km, 0.1 * in.radius_km) / cell_km, 2))); it > 0 && !in.height_km.empty(); it--) {
            for (std::size_t c = 0; c < cells; c++) {
                next[c] = 0.5 * v[c];
                for (const Edge &e : edges[c])
                    next[c] += 0.125 * v[e.to];
            }
            v.swap(next);
        }
        return v;
    };
    std::vector<double> felt(cells);
    for (t = 0; t < cells; t++)
        felt[t] = at(in.height_km, t, 0);
    felt = blurred(felt, FELT_KM);
    const std::vector<double> round = blurred(felt, ROUND_KM);

    // What the winds of the year carry off ground all under sand, m2 a year:
    // every gust carries its own, past what keeps grains moving, as the cube
    // of its shear (Kawamura 1951).
    const double keeps = sand_threshold_ms(in.gravity, in.air_kg_m3, in.grain_kg_m3);
    const double strength = 2.61 * in.air_kg_m3 / (in.gravity * 0.6 * in.grain_kg_m3) * YEAR_S;
    const double prevailing = in.wind_ms / EARTH_WIND_MS, gust = GUSTS * in.wind_ms;
    const double H = in.hadley_deg, reach_deg = std::min(std::abs(in.obliquity_deg), 180 - std::abs(in.obliquity_deg));
    const double shift = std::clamp(0.35 * reach_deg, 0.0, 0.6 * H);   // the rain belt's, at midsummer
    // Of the gusts' spread (Rayleigh), to the storm in a thousand hours: on Titan those alone move sand.
    constexpr double PART[] = {0.1, 0.3, 0.5, 0.7, 0.86, 0.955, 0.994, 0.9995}, SHARE[] = {0.2, 0.2, 0.2, 0.2, 0.12, 0.07, 0.009, 0.001};
    std::vector<std::array<double, 4>> carries(cells);
    std::vector<double> blows(cells, 0.0);
    double any = 0;
    for (t = 0; t < cells; t++) {
        carries[t] = {};
        const double loose = std::clamp(at(in.loose, t, 1), 0.0, 1.0);
        if (loose <= 0)
            continue;
        const Vec3 &d = dir[t];
        const double cl = std::max(std::hypot(d.x, d.z), 1e-9);
        const Vec3 east{d.z / cl, 0, -d.x / cl}, north = cross(d, east);
        const double open = std::clamp(std::exp((felt[t] - round[t]) / SHELTER_KM), 0.4, 1.4);
        const double lat = std::asin(std::clamp(d.y, -1.0, 1.0)) * 180 / PI;
        Vec3 net{0, 0, 0};   // the year's drift: gusts back and forth cancel
        for (int season = -1; season <= 1; season += 2) {
            double u, v;
            if (in.locked) {
                const Vec3 to{1 - d.x * d.x, -d.x * d.y, -d.x * d.z};   // toward noon, longest at the edge of night
                u = 4 * dot(to, east), v = 4 * dot(to, north);
            } else {
                const double x = (lat - season * shift) / H;
                u = NEAR_GROUND * steering_wind(lat - season * shift, H, in.contrast);
                v = -(std::abs(x) < 1 ? TRADES_MS : BEYOND_MS) * std::sin(PI * x) * std::clamp((90 - std::abs(lat)) / 15, 0.0, 1.0);
            }
            u *= prevailing, v *= prevailing;
            for (int p = 0; p < int(std::size(PART)); p++)
                for (int k = 0; k < 8; k++) {
                    const double g = gust * std::sqrt(-std::log(1 - PART[p])), b = (k + 0.5) * PI / 4;
                    const double e = open * (u + g * std::cos(b)), m = open * (v + g * std::sin(b)), wind = std::hypot(e, m), shear = SHEAR * wind;
                    if (shear <= keeps)
                        continue;
                    const double q = 0.5 * SHARE[p] / 8 * strength * loose * (shear - keeps) * (shear + keeps) * (shear + keeps);
                    blows[t] += q;
                    net = {net.x + q / wind * (e * east.x + m * north.x), net.y + q / wind * (e * east.y + m * north.y),
                           net.z + q / wind * (e * east.z + m * north.z)};
                }
        }
        for (std::size_t c = 0; c < 4; c++) {
            const double rise = (felt[edges[t][c].to] - felt[t]) / cell_km * 100;
            const double drift = std::max(dot(net, edges[t][c].out), 0.0) + 0.5 * blows[t] * WANDER_KM / in.radius_km * edges[t][c].conduct;
            carries[t][c] = drift * std::exp(-std::max(rise, 0.0) / STEEP_KM) / (in.radius_km * 1000 * area[t]);   // m a year off the cell
            any += carries[t][c];
        }
    }
    if (any <= 0)
        return out;

    // Worn out of the ground all the while, and blown on: a cell gives up sand
    // as it is covered in it, so thin sand is all on the move and deep sand
    // moves by its face alone. Each step is solved for its end (what is left
    // is a quadratic's root), so a long one is safe however hard it blows.
    std::vector<std::array<double, 4>> comes(cells);   // onto the cell from each neighbour, m a year
    std::vector<std::array<uint32_t, 4>> by(cells);
    std::vector<double> goes(cells, 0.0);
    for (t = 0; t < cells; t++)
        for (std::size_t c = 0; c < 4; c++) {
            const std::size_t from = edges[t][c].to;
            goes[t] += carries[t][c], comes[t][c] = 0, by[t][c] = uint32_t(from);
            for (std::size_t k = 0; k < 4; k++)
                if (edges[from][k].to == t)
                    comes[t][c] = carries[from][k] * area[from] / area[t];
        }
    const double dt = in.myr * 1e6 / STEPS;
    std::vector<double> dry(cells);   // of what blows in, the share its water doesn't swallow
    for (t = 0; t < cells; t++)
        dry[t] = 1 - at(in.sea, t, 0);
    std::vector<double> sand(cells, 0.0), black(cells, 0.0), under(cells, 0.0), had(cells), had_black(cells), tone(cells, 0.0);
    double made = 0, drowned = 0;
    const double km3 = std::pow(in.radius_km, 2) * 1e-3;   // a metre over a steradian
    for (int s = 0; s < STEPS; s++) {
        for (t = 0; t < cells; t++) {
            const double worn = at(in.made_m, t, 1) / STEPS;
            had[t] = sand[t] + worn, had_black[t] = black[t] + worn * at(in.dark, t, 1);
            made += worn * area[t] * km3;
        }
        for (int sweep = 0; sweep < 200; sweep++) {
            double worst = 0;
            for (std::size_t i = 0; i < cells; i++) {
                t = sweep % 2 ? cells - 1 - i : i;
                double all = had[t], dark = had_black[t];
                for (std::size_t c = 0; c < 4; c++) {
                    const std::size_t from = by[t][c];
                    const double in_ = dt * dry[t] * comes[t][c] * under[from];
                    all += in_, dark += in_ * tone[from];
                }
                const double half = 0.5 * (HALF_COVER_M + dt * goes[t] - all);
                const double left = goes[t] > 0 ? all * HALF_COVER_M / (half + std::sqrt(half * half + all * HALF_COVER_M)) : all;
                const double now = left / (left + HALF_COVER_M);
                worst = std::max(worst, std::abs(now - under[t]));
                sand[t] = left, under[t] = now, tone[t] = all > 0 ? dark / all : 0;
            }
            if (worst < 1e-4)
                break;
        }
        // What crossed each edge, both sides' books alike: none made or lost by the sweeps' last error.
        for (t = 0; t < cells; t++) {
            double blown_in = 0;
            for (std::size_t c = 0; c < 4; c++)
                blown_in += dt * comes[t][c] * under[by[t][c]];
            drowned += (1 - dry[t]) * blown_in * area[t] * km3;
            sand[t] = std::max(had[t] - dt * goes[t] * under[t] + dry[t] * blown_in, 0.0);
            black[t] = sand[t] * tone[t];
        }
    }
    std::vector<double> fluxes;
    for (t = 0; t < cells; t++)
        if (blows[t] > 0)
            fluxes.push_back(blows[t] / std::clamp(at(in.loose, t, 1), 1e-9, 1.0));
    std::nth_element(fluxes.begin(), fluxes.begin() + std::ptrdiff_t(fluxes.size() / 2), fluxes.end());
    out.flux_m2_yr = fluxes[fluxes.size() / 2];
    double blown = 0, loose_area = 0;
    for (t = 0; t < cells; t++)
        blown += area[t] * blows[t], loose_area += area[t] * std::clamp(at(in.loose, t, 1), 0.0, 1.0);
    blown /= std::max(loose_area, 1e-9);
    for (t = 0; t < cells; t++) {
        const double loose = std::clamp(at(in.loose, t, 1), 0.0, 1.0), worked = in.fallout ? 1 - std::exp(-blows[t] * in.myr * 1e6 / (DUNES_M * WORKED_KM * 1000)) : 1,
                     cover = worked * (1 - std::exp(-sand[t] / DUNES_M));
        out.sand_m[t] = float(sand[t]);
        out.cover[t] = float(loose * cover);
        out.swept[t] = float(loose * (1 - cover) * blows[t] / (blows[t] + blown));
        out.dark[t] = float(sand[t] > 0 ? black[t] / sand[t] : 0);
        out.lying_km3 += sand[t] * area[t] * km3;
    }
    out.made_km3 = made, out.drowned_km3 = drowned;
    return out;
}

}   // namespace ecumene::rock
