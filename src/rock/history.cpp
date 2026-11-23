#include "rock/history.hpp"

#include <algorithm>
#include <cmath>

#include "rock/plates.hpp"
#include "rock/rocky.hpp"

namespace ecumene::rock {

namespace {

constexpr double SPAN_MYR = 200;
constexpr int STEPS = 300;
constexpr int SEA_EVERY = 20;
constexpr int CASCADE_STEPS = 15;
constexpr double K = 0.5;                 // stream power, per Myr
constexpr double G = 1;                   // deposition
constexpr double D_KM2_MYR = 20;          // hillslope diffusion
constexpr double SUPPORT_MYR = 20;        // the crust floats back to its standing height
constexpr double HIGHEST_EARTH_KM = 9;    // what rock holds up at Earth's gravity
constexpr double RIVER_AREA_KM2 = 3e5;    // wet catchment where a river shows: the large ones, as seen from orbit
constexpr double NO_SEA = -1e9;
constexpr double LOAD_SINK = 0.7;         // sediment over mantle: about its density ratio
constexpr double RIFT_FLOOR_KM = -4.5;     // below the sea (or the datum): an ocean floor's depth

double smooth01(double x)
{
    x = std::clamp(x, 0.0, 1.0);
    return x * x * (3 - 2 * x);
}

// Rain by latitude, as rock_surface.comp lays it out (without the moisture).
double rain_belts(double lat_deg, double H)
{
    double storms = 0.6 * (1 - smooth01((1.57 * H - 80) / 10));
    double a = std::abs(lat_deg);
    return 0.2 + 0.85 * std::exp(-std::pow(lat_deg / (0.43 * H), 2)) +
           storms * std::exp(-std::pow((a - 1.57 * H) / (0.47 * H), 2));
}

double sea_level(const Grid &g, const std::vector<float> &h, double water_km)
{
    return water_km > 0 ? detail::level_holding(h, g.area_km2, water_km) : NO_SEA;
}

// The broad height: means over blocks c to a face edge (the same blocks at
// every level of the cascade), smoothed back.
std::vector<float> regional(const std::vector<float> &h, int n, int c)
{
    return upsample_faces(downsample_faces(h, n, c), c, n);
}

// One level's run: `steps` steps of `dt`, with uplift from `uplift_at(t)`.
template <typename Uplift>
void run(const Grid &g, std::vector<float> &h, std::vector<float> &sediment, const std::vector<float> &standing,
         const std::vector<float> &rain, const std::vector<float> &erod, double water_km, double highest_km, int blocks,
         int steps, double dt, double &sea, Uplift uplift_at)
{
    const std::size_t T = h.size();
    std::vector<float> up(T);
    for (int s = 0; s < steps; s++) {
        if (s % SEA_EVERY == 0)
            sea = sea_level(g, h, water_km);
        const std::vector<float> tect = uplift_at(s * dt);
        const std::vector<float> broad = regional(h, g.n, blocks);
        const double base = sea > NO_SEA ? sea : 0;
        for (std::size_t t = 0; t < T; t++) {
            // Belts lift less as they near what rock can hold up.
            const double room = std::clamp(1 - (double(h[t]) - base) / highest_km, 0.0, 1.0);
            // Rifts sink no deeper than an ocean floor: there the crust has
            // thinned to oceanic, and it stops.
            const double sink = std::clamp((double(h[t]) - base - RIFT_FLOOR_KM) / 1.0, 0.0, 1.0);
            const double lift = tect[t] > 0 ? tect[t] * room : tect[t] * sink;
            // Crust worn below its standing height floats back up (Airy
            // isostasy, regionally). Loads don't push it down: sediment on a
            // shelf would sink the deep ocean beside it with these blocks.
            const double support = double(h[t]) > sea ? std::max(0.0, double(standing[t]) - broad[t]) / SUPPORT_MYR : 0.0;
            up[t] = float(lift + support);   // the ocean floor is not lifted with the coast beside it
        }
        Routing r = route(g, h, rain, sea);
        Rates k;
        k.dt_myr = dt;
        k.K = K;
        k.G = G;
        k.D_km2_myr = D_KM2_MYR;
        k.sea_km = sea;
        const std::vector<float> before = h;
        step(g, h, sediment, up, erod, rain, k, r);
        // What is laid down sinks under its own weight (Airy, locally): the
        // crust gives way by LOAD_SINK of each deposit, so basins and shelves
        // keep room for more and the sea is not filled.
        for (std::size_t t = 0; t < T; t++) {
            const double laid = double(h[t]) - before[t] - double(up[t]) * dt;
            if (laid > 0)
                h[t] = float(double(h[t]) - LOAD_SINK * laid);
        }
    }
}

}   // namespace

std::vector<float> erodibility(int n, uint32_t seed, double contrast)
{
    std::vector<Vec3> dir(std::size_t(6) * std::size_t(n) * std::size_t(n));
    for (int f = 0, t = 0; f < 6; f++)
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++, t++)
                dir[std::size_t(t)] = cube_texel_direction(f, i, j, n);
    // Octaves from about a radian down to the texel.
    int octaves = 1;
    while ((1 << octaves) < 2 * n)
        octaves++;
    std::vector<float> v = value_fbm(dir, seed ^ 0x65726F64u, 1.0, octaves);   // "erod"
    for (float &x : v)
        x = float(std::exp(contrast * x));
    return v;
}

std::vector<float> rain_field(const Grid &g, double strength, double hadley_deg, bool locked)
{
    std::vector<float> r(g.dir.size());
    for (std::size_t t = 0; t < r.size(); t++)
        r[t] = float(strength * (locked ? 0.3 + 0.7 * std::max(0.0, g.dir[t].x)
                                        : rain_belts(latitude(g.dir[t]) * 180 / M_PI, hadley_deg)));
    return r;
}

std::vector<float> rivers(const Grid &g, const std::vector<float> &h, const std::vector<float> &rain, double sea_km)
{
    Routing r = route(g, h, rain, sea_km);
    std::vector<float> out(h.size(), 0);
    for (std::size_t t = 0; t < h.size(); t++)
        if (double(h[t]) > sea_km && r.wet_km2[t] > 0)
            out[t] = float(smooth01(std::log10(r.wet_km2[t] / RIVER_AREA_KM2) / 1.2 + 0.4));
    return out;
}

History run_history(const HistoryInput &in)
{
    const int n = in.history_n;
    const Grid g = make_grid(n, in.radius_km);
    const std::size_t T = g.dir.size();
    const Plates plates = make_plates(g, in.seed, in.continents);
    const std::vector<Belt> windows = belts(plates, in.seed, SPAN_MYR);
    const double active = smooth01(in.continents / 0.8);   // belts fade with the continents, as the crust does
    const double highest = std::clamp(HIGHEST_EARTH_KM * 9.81 / std::max(in.gravity, 0.1), 5.0, 30.0);

    std::vector<float> h = crust_km(plates, g, in.continents), sediment(T, 0);
    for (std::size_t t = 0; t < T; t++)
        h[t] += in.crust_256[t];
    const int blocks = std::max(2, n / 16);
    const std::vector<float> standing = regional(h, n, blocks);
    const std::vector<float> rain = rain_field(g, in.rain_strength, in.hadley_deg, in.locked);
    const std::vector<float> erod = erodibility(n, in.seed, in.erodibility_contrast);

    auto uplift = [&](double t) {
        std::vector<float> u = uplift_km_myr(plates, windows, g, t);
        for (float &v : u)
            v = float(v * active);
        return u;
    };
    double sea = NO_SEA;
    const double dt = SPAN_MYR / STEPS;
    run(g, h, sediment, standing, rain, erod, in.water_km, highest, blocks, STEPS, dt, sea, uplift);

    History out;
    if (in.out_n > n) {
        // Each level adds what lies below the history grid's texel, and keeps
        // what lies above it: after its steps, its means over the history
        // grid's texels are put back.
        const std::vector<float> settled = h;
        std::vector<float> last = uplift(SPAN_MYR), keep = standing;
        int m = n;
        while (m < in.out_n) {
            const int next = m * 2;
            h = upsample_faces(h, m, next);
            sediment = upsample_faces(sediment, m, next);
            last = upsample_faces(last, m, next);
            keep = upsample_faces(keep, m, next);
            m = next;
            const Grid lg = make_grid(m, in.radius_km);
            const std::vector<float> lrain = rain_field(lg, in.rain_strength, in.hadley_deg, in.locked);
            const std::vector<float> lerod = erodibility(m, in.seed, in.erodibility_contrast);
            const std::vector<float> &fixed = last;
            run(lg, h, sediment, keep, lrain, lerod, in.water_km, highest, blocks, CASCADE_STEPS, dt * n / m, sea,
                [&](double) { return fixed; });
            std::vector<float> drift = downsample_faces(h, m, n);
            for (std::size_t t = 0; t < drift.size(); t++)
                drift[t] -= settled[t];
            drift = upsample_faces(drift, n, m);
            for (std::size_t t = 0; t < h.size(); t++)
                h[t] -= drift[t];
        }
    } else if (in.out_n < n) {
        h = downsample_faces(h, n, in.out_n);
        sediment = downsample_faces(sediment, n, in.out_n);
    }
    const Grid og = make_grid(in.out_n, in.radius_km);
    out.sea_km = sea_level(og, h, in.water_km);
    out.river = rivers(og, h, rain_field(og, in.rain_strength, in.hadley_deg, in.locked), out.sea_km);
    out.height = std::move(h);
    out.sediment = std::move(sediment);
    return out;
}

}   // namespace ecumene::rock
