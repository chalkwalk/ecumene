#include "rock/hotspots.hpp"
#include "rock/history.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <unordered_map>

#include "core/cube.hpp"

#include "rock/basement.hpp"
#include "rock/climate.hpp"
#include "rock/pools.hpp"
#include "rock/lid.hpp"
#include "rock/plates.hpp"
#include "rock/rocky.hpp"

namespace ecumene::rock {

namespace {

constexpr double SPAN_MYR = HISTORY_SPAN_MYR;
constexpr double REPAVED = 5;   // no ground on a lid is older than this many times its mean age
constexpr int DRY_BROAD_EVERY = 8;   // steps between a dry world's broad heights
constexpr int STEPS = 300;
constexpr int SEA_EVERY = 20;
constexpr int CASCADE_STEPS = 15, CASCADE_PARTS = 5;
// The finer levels: how much longer their steps are than the history's own
// (over their texel), for valleys to be cut in; their hillslope creep (the
// history's stands for all the wear under its 39 km texels, theirs for less);
// and over how many of the history's texels they keep its mean height.
constexpr double LEVEL_TIME = 6, LEVEL_D_KM2_MYR = 1;
constexpr int KEEP_TEXELS = 4;
constexpr double PUT_BACK = 0.7;   // the share of a part's drift the next one makes good: all of it overshoots
// The ocean floor, past the continents' slopes, doesn't fill. Plates take
// it, and what lands on it, down their trenches; without them, the mantle that flows in to lift a
// worn continent (the support below) leaves from under the floor, which sinks by as much.
constexpr double FLOOR_SHARE = 0.6;   // of the median depth of the sea (Earth: past ~2.5 km of 4.2)
constexpr double ICE_AGES_MYR = 2.6;      // how long the ice ages have come and gone (the Quaternary)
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

// The sea's level, and its level in an ice age, by the ice each keeps on land.
struct Seas {
    IceAge age;
    double now = NO_SEA, low = NO_SEA, full = NO_SEA;   // full: with none of its water in ice
    double floor_km = 1e9;   // how far under the sea its floor begins, past the slopes
};

Seas sea_levels(const Grid &g, const std::vector<float> &h, double water_km,
                const std::function<LandIce(const std::vector<double> &)> &land_ice)
{
    Seas s;
    s.now = s.low = s.full = sea_level(g, h, water_km);
    if (water_km <= 0)
        return s;
    std::vector<float> under;
    for (float v : h)
        if (v < s.now)
            under.push_back(float(s.now - v));
    if (!under.empty()) {
        std::nth_element(under.begin(), under.begin() + std::ptrdiff_t(under.size() / 2), under.end());
        s.floor_km = FLOOR_SHARE * under[under.size() / 2];
    }
    if (!land_ice)
        return s;
    std::vector<int> band(h.size());
    for (std::size_t t = 0; t < h.size(); t++)
        band[t] = climate_band(g.dir[t].y);
    const LandIce ice = land_ice(land_by_band(h, g.area_km2, band, s.now));
    s.age = ice.age;
    if (ice.now_km > 0)
        s.now = sea_level(g, h, water_km - ice.now_km);
    s.low = ice.cold_km > ice.now_km ? sea_level(g, h, water_km - ice.cold_km) : s.now;
    return s;
}

// One averaging pass over each texel and its neighbours (across face edges).
void average(const Grid &g, std::vector<float> &v)
{
    std::vector<float> out(v.size());
    for (uint32_t t = 0; t < v.size(); t++) {
        const uint32_t *nb = &g.nb[std::size_t(t) * 8];
        double sum = v[t];
        for (int k = 0; k < g.nbn[t]; k++)
            sum += v[nb[k]];
        out[t] = float(sum / (1 + g.nbn[t]));
    }
    v.swap(out);
}

constexpr double META_KM = 3;      // belt uplift that turns the rock it squeezes metamorphic
constexpr double ARC_LAY_KM = 0.5;  // arc uplift that lays a volcanic layer
constexpr double RIDGE_KM = 60;     // new ocean crust this near an opening boundary

// The plates and their belts' windows, for the rock they make: belts
// metamorphose, arcs lay volcanics, ridges make new ocean crust.
struct Tectonics {
    const Plates *plates = nullptr;
    const std::vector<Belt> *windows = nullptr;
    double texel_km = 0;
};

void rework_by_plates(const Tectonics &tec, RockState &state, const std::vector<float> &tect,
                      const std::vector<float> &arc, double dt, double now)
{
    const Plates &p = *tec.plates;
    const std::vector<Belt> &w = *tec.windows;
    const double ridge_km = std::max(RIDGE_KM, tec.texel_km);   // at least the boundary's own texels
    for (std::size_t t = 0; t < tect.size(); t++) {
        if (state.rock[t] == uint8_t(Rock::Ice) || state.below[t] == uint8_t(Rock::Ice))
            continue;   // an icy crust, under its cover too: no silicate belts, arcs or ridges
        state.strain_km[t] += float(std::max(0.0, double(tect[t] - arc[t]) * dt));
        if (state.strain_km[t] > META_KM) {
            rework(state, t, Rock::Metamorphic, now);
            state.strain_km[t] = 0;
        }
        state.arc_km[t] += float(std::max(0.0, double(arc[t]) * dt));
        if (state.arc_km[t] > ARC_LAY_KM) {
            lay_down(state, t, Rock::Arc, state.arc_km[t], now);
            state.arc_km[t] = 0;
        }
        const uint16_t k = p.boundary.empty() ? uint16_t(0) : p.boundary[t];
        if (!p.convergence_km_myr.empty() && p.convergence_km_myr[t] < 0 && p.to_boundary_km[t] < ridge_km &&
            p.land[t] < 0.5f && k < w.size() && now >= w[k].start_myr && now < w[k].end_myr)
            rework(state, t, Rock::Basalt, now);
    }
}

// The carve: a crater's fresh shape pressed into `h` (km) at the history's
// grid — a flat-floored bowl to `depth`, a rim of RIM_OVER_DEPTH of it, its
// ejecta thinning as x^-3 out to 2.5 radii — the floor's rock remade as melt
// sheet (basalt), the rim's broken to regolith. The basin is compensated as it
// forms (its broad shape lowers `standing`, so the crust does not float it
// back). Returns its rim-to-floor relief as carved.
constexpr double RIM_OVER_DEPTH = 0.3, CARVE_REACH = 2.5;
// Craters older than the run are worn before it: depth times
// exp(-Myr before the run x rain strength x PRE_WEAR).
constexpr double PRE_WEAR = 1e-3;

std::size_t nearest_texel(const Grid &g, const Vec3 &d)
{
    const FacePoint p = cube_face_point(d);
    const int n = g.n, i = std::clamp(int((p.a * 0.5 + 0.5) * n), 0, n - 1),
              j = std::clamp(int((p.b * 0.5 + 0.5) * n), 0, n - 1);
    return (std::size_t(p.face) * std::size_t(n) + std::size_t(j)) * std::size_t(n) + std::size_t(i);
}

double crater_relief(const Grid &g, const std::vector<float> &h, const Carve &cv)
{
    const double r = cv.radius_km / g.radius_km, near = std::cos(std::min(1.1 * r, M_PI));
    double floor = 0, fn = 0, rim = 0, rn = 0;
    for (std::size_t t = 0; t < g.dir.size(); t++) {
        const Vec3 &d = g.dir[t];
        const double c = d.x * cv.c.x + d.y * cv.c.y + d.z * cv.c.z;
        if (c < near)
            continue;   // past the rim's ring: a dot is cheaper than the angle
        const double x = std::acos(std::clamp(c, -1.0, 1.0)) / r;
        if (x < 0.5)
            floor += h[t], fn++;
        else if (x > 0.9 && x < 1.1)
            rim += h[t], rn++;
    }
    return fn > 0 && rn > 0 ? rim / rn - floor / fn : 0;
}

double carve(const Grid &g, std::vector<float> &h, std::vector<float> &carved_delta, RockState &state,
             const Carve &cv, double depth_km, double now_myr)
{
    const std::size_t T = g.dir.size();
    const double r = cv.radius_km / g.radius_km, rim_km = RIM_OVER_DEPTH * depth_km;
    const double reach = std::cos(std::min(CARVE_REACH * r, M_PI));
    // The surroundings' mean (1 to 2 radii): the floor and rim are set from it.
    double around = 0, an = 0;
    std::vector<std::pair<std::size_t, double>> in;
    for (std::size_t t = 0; t < T; t++) {
        const Vec3 &d = g.dir[t];
        const double c = d.x * cv.c.x + d.y * cv.c.y + d.z * cv.c.z;
        if (c < reach)
            continue;
        const double x = std::acos(std::clamp(c, -1.0, 1.0)) / r;
        if (x >= CARVE_REACH)
            continue;
        in.push_back({t, x});
        if (x > 1 && x < 2)
            around += h[t], an++;
    }
    if (in.empty())
        return 0;
    around = an > 0 ? around / an : 0;
    const double tail = rim_km * std::pow(CARVE_REACH, -3.0);
    for (const auto &[t, x] : in) {
        float delta;
        if (x < 1)   // the bowl: flat floor, steep wall up to the rim
            delta = float(around + rim_km - (depth_km + rim_km) * (1 - std::pow(x, 6)) - h[t]);
        else         // the ejecta, over what was there
            delta = float(std::max(0.0, rim_km * std::pow(x, -3.0) - tail));
        h[t] += delta;
        carved_delta[t] += delta;
        if (x < 0.7)
            rework(state, t, Rock::Basalt, now_myr);
        else if (x > 0.9 && x < 1.2)
            state.regolith_km[t] += float(0.05 * depth_km);
    }
    return crater_relief(g, h, cv);
}

// The carves' compensation, once for a batch (broad_height is linear, so one
// pass over their summed change is each one's in turn): `standing` lowered by
// the broad shape of what was carved, and the sum cleared.
void compensate(const Grid &g, std::vector<float> &standing, std::vector<float> &carved_delta)
{
    const std::vector<float> broad = broad_height(g, carved_delta, g.n);
    for (std::size_t t = 0; t < standing.size(); t++)
        standing[t] += broad[t];
    std::fill(carved_delta.begin(), carved_delta.end(), 0.0f);
}

// One level's run: `steps` steps of `dt`, from the clock's `t0_myr`, with
// uplift from `uplift_at(t, arc)` (the arc's part into `arc`). The rock state
// changes with it: worn, buried, weathered; with `tec`, reworked by the plates.
template <typename Uplift>
void run(const Grid &g, std::vector<float> &h, std::vector<float> &sediment, std::vector<float> &standing,
         const std::vector<float> &rain, const std::vector<float> &erod, double water_km, double highest_km,
         uint32_t seed, int steps, double dt, double &sea, Uplift uplift_at, RockState &state, double t0_myr,
         const Tectonics *tec, const std::vector<Carve> *carves = nullptr, std::vector<Carved> *carved = nullptr,
         std::vector<float> *lowered = nullptr, std::vector<float> *buried = nullptr,
         const std::function<LandIce(const std::vector<double> &)> &land_ice = {}, double creep_km2_myr = D_KM2_MYR)
{
    const std::size_t T = h.size();
    std::vector<float> up(T), arc(T, 0), rain_rel(T, 0);
    double mean_rain = 0;
    for (float r : rain)
        mean_rain += r;
    mean_rain /= double(std::max<std::size_t>(T, 1));
    // Hillslopes creep by what weathers them (rain, frost, roots): a rainless
    // world's slopes stand.
    const double creep = creep_km2_myr * smooth01(mean_rain / 0.1);
    std::vector<float> carved_delta;   // a step's carves' change, for their compensation
    if (mean_rain > 0)
        for (std::size_t t = 0; t < T; t++)
            rain_rel[t] = float(rain[t] / mean_rain);
    const bool dry = mean_rain <= 0 && water_km <= 0;
    std::vector<float> broad;
    Seas seas;
    bool icy = false;
    for (int s = 0; s < steps; s++) {
        const double now = t0_myr + s * dt;
        if (carves) {   // the craters that land in this step
            bool any = false;
            for (const Carve &cv : *carves)
                if (cv.clock_myr >= now && cv.clock_myr < now + dt) {
                    const std::size_t at = nearest_texel(g, cv.c);
                    if (cv.clock_myr < state.formed_myr[at])
                        continue;   // older than the ground there now: not this ground's
                    if (carved_delta.empty())
                        carved_delta.assign(T, 0.0f);
                    const double fresh = carve(g, h, carved_delta, state, cv, cv.depth_km, now);
                    any = true;
                    if (carved)
                        carved->push_back({cv.id, fresh, 0});
                }
            if (any)
                compensate(g, standing, carved_delta);
        }
        // The ice ages come last: the sea stands low while rivers cut down to
        // it across the bared shelf, and its return drowns their valleys.
        // (`sea` goes back to today's at the end.)
        const bool ice_ages = now + 0.5 * dt >= SPAN_MYR - ICE_AGES_MYR;
        if (s % SEA_EVERY == 0 || (ice_ages && !icy)) {
            seas = sea_levels(g, h, water_km, land_ice);
            icy = ice_ages;
            if (icy && seas.now > NO_SEA && std::getenv("ECUMENE_ROCK_DEBUG"))
                std::fprintf(stderr, "rock: ice ages at %d: sea %.3f km, low %.3f, floor past %.2f\n", g.n, seas.now, seas.low, seas.floor_km);
        }
        sea = ice_ages ? seas.low : seas.now;
        const std::vector<float> tect = uplift_at(s * dt, &arc);
        // A dry world's ground moves only as it is lifted, slowly: its broad
        // height is taken every few steps (the bake's budget).
        if (!dry || s % DRY_BROAD_EVERY == 0 || broad.empty())
            broad = broad_height(g, h, g.n);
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
            // shelf would sink the deep ocean beside it at this breadth.
            const double support = double(h[t]) > sea ? std::max(0.0, double(standing[t]) - broad[t]) / SUPPORT_MYR : 0.0;
            up[t] = float(lift + support);   // the ocean floor is not lifted with the coast beside it
        }
        if (dry) {
            // A dry world: nothing wears or carries; the ground moves only as
            // it is lifted (and the carves above).
            for (std::size_t t = 0; t < T; t++)
                h[t] = float(double(h[t]) + double(up[t]) * dt);
            if (tec)
                rework_by_plates(*tec, state, tect, arc, dt, now);
            weather(state, rain_rel, h, sea, dt);
            continue;
        }
        Rates k;
        k.dt_myr = dt;
        k.K = K;
        k.G = G;
        k.D_km2_myr = creep;
        k.sea_km = sea;
        k.trench_km = seas.floor_km;
        const std::vector<float> before = h, sed_before = sediment;
        // How hard the ground is: its rock, its age, its cover; the noise varies it within a kind.
        // Normalised each step, so the land's mean stays the noise's: the rock
        // moves where the world wears, not how fast it does on the whole.
        const double norm = erodibility_norm(state, sediment, erod, h, sea, now);
        const std::vector<float> hard = erodibility_from_state(state, sediment, erod, now, norm);
        advance(g, h, sediment, up, hard, rain, k, seed * 7919u + uint32_t(s) + 1);   // a new draw each step
        // The bedrock (the surface less its loose cover) lowered by erosion,
        // before the load sink, which lowers the crust, not the rock on it.
        for (std::size_t t = 0; t < T; t++) {
            const double worn = double(before[t]) - sed_before[t] + double(up[t]) * dt - (double(h[t]) - sediment[t]);
            wear(state, t, worn);
            if (lowered && worn > 0)
                (*lowered)[t] += float(worn);
        }
        // What is laid down sinks under its own weight (Airy, locally): the
        // crust gives way by LOAD_SINK of each deposit, so basins and shelves
        // keep room for more and the sea is not filled.
        for (std::size_t t = 0; t < T; t++) {
            const double laid = double(h[t]) - before[t] - double(up[t]) * dt;
            if (laid > 0) {
                h[t] = float(double(h[t]) - LOAD_SINK * laid);
                if (buried)
                    (*buried)[t] += float(laid);
            }
        }
        bury(state, sediment, now);
        if (tec)
            rework_by_plates(*tec, state, tect, arc, dt, now);
        weather(state, rain_rel, h, sea, dt);
    }
    if (steps > 0)
        sea = seas.now;
}

// A belt doesn't rise as one swell: its crust is sliced by thrusts and folded
// into ranges along it, tens of km apart, each running some hundreds of km
// before the next takes over. Uplift, where there is any, in ranges as narrow as
// the level can hold (four texels), its mean over a range unchanged.
void into_ranges(const Grid &g, std::vector<float> &up, const std::vector<float> &to_boundary_km, uint32_t seed)
{
    constexpr double NARROWEST_KM = 25, WIDEST_KM = 80;   // from crest to crest (the Zagros' folds to the Andes' ranges)
    const double texel_km = g.radius_km * M_PI / 2 / g.n, apart = std::max(4 * texel_km, NARROWEST_KM);
    if (apart > WIDEST_KM)
        return;
    const std::vector<float> bend = value_fbm(g.dir, seed ^ 0x72616E67u, g.radius_km / 400, 3);   // "rang"
    const std::vector<float> run_out = value_fbm(g.dir, seed ^ 0x73746F70u, g.radius_km / 250, 2);   // "stop"
    for (std::size_t t = 0; t < up.size(); t++)
        if (up[t] > 0)
            up[t] *= float(1 + std::sin(2 * M_PI * (to_boundary_km[t] / apart + 1.5 * bend[t])) * smooth01(0.6 + run_out[t]));
}

}   // namespace

std::vector<float> broad_height(const Grid &g, const std::vector<float> &h, int n)
{
    // Down to a quarter, averaged there until it is about 600 km broad, back
    // up, and averaged a little more so the bilinear step leaves no kinks.
    constexpr double BROAD_KM = 600;
    const int c = std::max(2, n / 4);
    const Grid coarse = make_grid(c, g.radius_km);
    std::vector<float> v = downsample_faces(h, n, c);
    const double texel_km = g.radius_km * M_PI / 2 / c;
    const int passes = std::clamp(int(std::lround(std::pow(BROAD_KM / texel_km, 2) / 1.33)), 1, 60);
    for (int p = 0; p < passes; p++)
        average(coarse, v);
    v = upsample_faces(v, c, n);
    for (int p = 0; p < 3; p++)
        average(g, v);
    return v;
}

std::vector<float> tectonic_uplift(const Plates &p, const std::vector<Belt> &b, const Grid &g, double t_myr,
                                   std::vector<float> *arc_out)
{
    constexpr double BEND_KM = 100;   // crust bends over about this much
    std::vector<float> arc;
    std::vector<float> u = uplift_km_myr(p, b, g, t_myr, &arc);
    const double texel_km = g.radius_km * M_PI / 2 / g.n;
    const int passes = std::clamp(int(std::lround(std::pow(BEND_KM / texel_km, 2) / 1.33)), 2, 30);
    for (int k = 0; k < passes; k++) {
        average(g, u);
        average(g, arc);
    }
    // The arc's envelope bends with the crust; its volcanoes stand where they erupt.
    for (std::size_t t = 0; t < u.size(); t++) {
        arc[t] *= p.volcanic.empty() ? 1.0f : p.volcanic[t];
        u[t] += arc[t];
    }
    if (arc_out)
        *arc_out = std::move(arc);
    return u;
}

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

std::vector<float> rain_field(const Grid &g, double strength, double hadley_deg, const std::vector<float> &noon_rain)
{
    std::vector<float> r(g.dir.size());
    if (!noon_rain.empty()) {
        const int n = int(std::lround(std::sqrt(double(noon_rain.size()) / 6)));
        r = n == g.n ? noon_rain : n < g.n ? upsample_faces(noon_rain, n, g.n) : downsample_faces(noon_rain, n, g.n);
        for (float &v : r)
            v *= float(strength);
        return r;
    }
    for (std::size_t t = 0; t < r.size(); t++)
        r[t] = float(strength * rain_belts(latitude(g.dir[t]) * 180 / M_PI, hadley_deg));
    return r;
}

std::vector<float> rivers(const Grid &g, const std::vector<float> &h, const std::vector<float> &rain, double sea_km,
                          uint32_t seed)
{
    Routing r = route(g, h, rain, sea_km, seed);
    std::vector<float> out(h.size(), 0);
    for (std::size_t t = 0; t < h.size(); t++)
        if (double(h[t]) > sea_km && r.wet_km2[t] > 0)
            out[t] = float(smooth01(std::log10(r.wet_km2[t] / RIVER_AREA_KM2) / 1.2 + 0.4));
    return out;
}

Basement run_basement(const HistoryInput &in, const std::vector<float> &land, std::vector<Carved> *carved)
{
    const int n = in.history_n, m = std::min(BASEMENT_N, n);
    const Grid g = make_grid(m, in.radius_km);
    const std::size_t T = g.dir.size();
    const uint32_t seed = in.seed ^ BASEMENT_SEED;
    Plates old = make_plates(g, seed, in.continents);
    old.land = m == n ? land : downsample_faces(land, n, m);   // today's continents, met by older boundaries
    old.broad_land = broad_land(g, old.land);
    const std::vector<Belt> windows = belts(old, seed, BASEMENT_BELTS_MYR);
    const double active = smooth01(in.continents / 0.8);
    const double highest = std::clamp(HIGHEST_EARTH_KM * 9.81 / std::max(in.gravity, 0.1), 5.0, 30.0);

    std::vector<float> h = crust_km(old, g, in.continents), sediment(T, 0);
    const std::vector<float> crust = m == n ? in.crust_256 : downsample_faces(in.crust_256, n, m);
    for (std::size_t t = 0; t < T; t++)
        h[t] += crust[t];
    const std::vector<float> start = h;
    std::vector<float> standing = broad_height(g, h, m);
    const std::vector<float> rain = rain_field(g, in.rain_strength, in.hadley_deg, in.noon_rain);
    const std::vector<float> erod = erodibility(m, seed, in.erodibility_contrast);
    RockState state = initial_rock(old, T, in.ice);
    const Tectonics tec{&old, &windows, in.radius_km * M_PI / 2 / m};
    double sea = NO_SEA;
    run(g, h, sediment, standing, rain, erod, in.water_km, highest, seed, BASEMENT_STEPS,
        BASEMENT_SPAN_MYR / BASEMENT_STEPS, sea,
        [&](double t, std::vector<float> *arc) {
            std::vector<float> u = tectonic_uplift(old, windows, g, t, arc);
            for (float &v : u)
                v = float(v * active);
            if (arc)
                for (float &v : *arc)
                    v = float(v * active);
            return u;
        },
        state, -(BASEMENT_SPAN_MYR + BASEMENT_GAP_MYR), &tec, &in.carves, carved);

    // What pass 1 built and wore, on the continents only (the old ocean floor
    // has gone down trenches since), its mean there taken out: the crust
    // floats at its own level, the relief is what is new. Its old rifts have
    // filled with sediment since: none lies deeper than BASEMENT_TROUGH_KM.
    std::vector<float> relief(T, 0);
    double sum = 0, area = 0;
    for (std::size_t t = 0; t < T; t++) {
        const double w = double(old.land[t]) * g.area_km2[t];
        sum += (double(h[t]) - start[t]) * w;
        area += w;
    }
    const double mean = area > 0 ? sum / area : 0;
    // The fill is the rain's: a dry world's troughs stay open. What fills
    // them is laid down as sedimentary rock.
    const double fills = smooth01(in.rain_strength / 0.3);
    for (std::size_t t = 0; t < T; t++) {
        const double raw = double(h[t]) - start[t] - mean, floor = -BASEMENT_TROUGH_KM - (1 - fills) * 1e3;
        if (raw < floor && old.land[t] > 0.5f)
            lay_down(state, t, Rock::Sedimentary, floor - raw, -BASEMENT_GAP_MYR);
        relief[t] = float(std::max(raw, floor) * double(old.land[t]));
    }
    Basement b;
    b.relief_km = m == n ? relief : upsample_faces(relief, m, n);
    b.state = m == n ? state : resample_state(state, m, n);
    return b;
}

Basement run_lid_basement(const HistoryInput &in, const std::vector<Plume> &p, std::vector<Carved> *carved)
{
    const int n = in.history_n, m = std::min(BASEMENT_N, n);
    const Grid g = make_grid(m, in.radius_km);
    const std::size_t T = g.dir.size();
    const double highest = std::clamp(HIGHEST_EARTH_KM * 9.81 / std::max(in.gravity, 0.1), 5.0, 30.0);
    std::vector<float> h = m == n ? in.crust_256 : downsample_faces(in.crust_256, n, m), sediment(T, 0);
    const std::vector<float> start = h;
    std::vector<float> standing = broad_height(g, h, m);
    const std::vector<float> rain = rain_field(g, in.rain_strength, in.hadley_deg, in.noon_rain);
    const std::vector<float> erod = erodibility(m, in.seed ^ BASEMENT_SEED, in.erodibility_contrast);
    RockState state = initial_rock(make_plates(g, in.seed, 0), T, in.ice);
    std::fill(state.formed_myr.begin(), state.formed_myr.end(), float(in.crust_formed_myr));
    const PlumeField field = plume_field(g, p);
    const double t0 = LID_FROM_MYR;
    double sea = NO_SEA;
    run(g, h, sediment, standing, rain, erod, in.water_km, highest, in.seed ^ BASEMENT_SEED, BASEMENT_STEPS,
        BASEMENT_SPAN_MYR / BASEMENT_STEPS, sea,
        [&](double t, std::vector<float> *arc) {
            if (arc)
                arc->assign(T, 0.0f);
            return plume_uplift(field, t0 + t, BASEMENT_SPAN_MYR / BASEMENT_STEPS);
        },
        state, t0, nullptr, &in.carves, carved);
    std::vector<float> relief(T);
    for (std::size_t t = 0; t < T; t++)
        relief[t] = h[t] - start[t];
    Basement b;
    b.relief_km = m == n ? relief : upsample_faces(relief, m, n);
    b.state = m == n ? state : resample_state(state, m, n);
    return b;
}

History run_history(const HistoryInput &in)
{
    const int n = in.history_n;
    const Grid g = make_grid(n, in.radius_km);
    const std::size_t T = g.dir.size();
    std::pair<Plates, std::vector<Belt>> own;
    if (in.plates_given)
        own = in.plates_given(g);
    else {
        own.first = make_plates(g, in.seed, in.continents);
        own.second = belts(own.first, in.seed, SPAN_MYR);
    }
    const Plates &plates = own.first;
    const std::vector<Belt> &windows = own.second;
    const double active = smooth01(in.continents / 0.8);   // belts fade with the continents, as the crust does
    const double highest = std::clamp(HIGHEST_EARTH_KM * 9.81 / std::max(in.gravity, 0.1), 5.0, 30.0);

    // The ocean floor's age from its ridges at the history's end: its depth
    // (deeper as it cools) and its basalt's age.
    const std::vector<float> floor_age = floor_age_myr(plates, windows, g, SPAN_MYR);
    std::vector<float> h = crust_km(plates, g, in.continents, &floor_age), sediment(T, 0);
    for (std::size_t t = 0; t < T; t++)
        h[t] += in.crust_256[t];
    RockState state = initial_rock(plates, T, in.ice, &floor_age);
    if (in.continents <= 0 && in.ice < 0.5)   // a lid: its crust as old as its surface
        std::fill(state.formed_myr.begin(), state.formed_myr.end(), float(in.crust_formed_myr));
    std::vector<Carved> carved;   // each carve as it landed; its end relief below
    // A lid world's plumes: pass 1 grows them from the lid's start, the quiet
    // gap adds what grew in it, pass 2 grows the rest. On a world with plates
    // then and a lid now, pass 1 is the plates' (3a's basement, at the plate
    // strength it had), and the lid and its plumes begin with pass 2.
    const double oldest = SPAN_MYR - REPAVED * (SPAN_MYR - in.crust_formed_myr);   // of a lid's ground
    const bool plates_then = in.lid && in.basement_continents > 0;
    const double lid_from = plates_then ? 0.0 : LID_FROM_MYR;
    const std::vector<Plume> plumes =
        in.lid ? make_plumes(in.seed, in.plumes, in.radius_km, in.gravity, lid_from) : std::vector<Plume>{};
    const PlumeField field = plume_field(g, plumes);
    const bool plumes_on = !plumes.empty(), lid_basement = plumes_on && !plates_then;
    if (lid_basement) {
        const Basement b = run_lid_basement(in, plumes, &carved);
        for (std::size_t t = 0; t < T; t++)
            h[t] += b.relief_km[t];
        state = b.state;
        const std::vector<float> gap = plume_uplift(field, -BASEMENT_GAP_MYR, BASEMENT_GAP_MYR);
        for (std::size_t t = 0; t < T; t++)
            h[t] += float(gap[t] * BASEMENT_GAP_MYR);
    }
    if (plates_then) {
        HistoryInput then = in;
        then.continents = in.basement_continents;
        // Lava repaves the old continents too: of ground renewed every `life`
        // on average, under 1% is older than five times that (Io's craters:
        // none), so neither is what landed on it.
        then.carves.erase(std::remove_if(then.carves.begin(), then.carves.end(),
                                         [&](const Carve &cv) { return cv.clock_myr < oldest; }),
                          then.carves.end());
        const Plates old = make_plates(g, in.seed, in.basement_continents);
        const Basement b = run_basement(then, old.land, &carved);
        // The plates have stopped; the continents' light crust floats still,
        // over a floor all old and cold now, with no ridges.
        const std::vector<float> crust = crust_km(old, g, in.basement_continents);
        for (std::size_t t = 0; t < T; t++) {
            h[t] += float(in.old_granite * crust[t]) + b.relief_km[t];
            if (old.land[t] > 0.5f && b.state.formed_myr[t] >= oldest) {
                state.rock[t] = b.state.rock[t];
                state.below[t] = b.state.below[t];
                state.top_km[t] = b.state.top_km[t];
                state.formed_myr[t] = b.state.formed_myr[t];
                state.regolith_km[t] = b.state.regolith_km[t];
            }
        }
    }
    std::vector<Fracture> fractures;
    std::vector<uint8_t> canyon;   // where the canyon cut: the lava plains leave it open
    const double life = SPAN_MYR - in.crust_formed_myr;   // the lid's age, Myr
    if (in.lid && in.tessera > 0)   // the overturn: the old crust crumpled, its heights left standing
        make_tessera(g, h, state, in.tessera, in.seed, life, &fractures);
    if (plumes_on) {
        // The load cracks the lid, and opens a canyon on its flank before
        // pass 2 (which wears it where it rains). Dated over the lid's life.
        const double te = elastic_lid_km(in.heat, in.gravity, in.radius_km);
        load_fractures(g, plumes, te, in.gravity, life, in.seed, &fractures);
        const std::vector<float> uncut = h;
        const std::size_t first = fractures.size();
        open_canyon(g, h, plumes, in.rift, te, in.seed, life, &fractures);
        // The canyon system, the trough cut here and its side canyons drawn
        // later alike: the lava plains leave it open.
        canyon.assign(h.size(), 0);
        for (std::size_t t = 0; t < h.size(); t++)
            canyon[t] = uncut[t] - h[t] > 0.05f;
        const double texel_km = in.radius_km * M_PI / 2 / n;
        for (std::size_t f = first; f < fractures.size(); f++) {
            const double reach = (0.5 * fractures[f].width_km + texel_km) / in.radius_km;
            for (const Vec3 &p : fractures[f].path) {   // a flood out from the point's texel
                auto near = [&](std::size_t u) {
                    const double dx = g.dir[u].x - p.x, dy = g.dir[u].y - p.y, dz = g.dir[u].z - p.z;
                    return 2 * std::asin(std::min(1.0, 0.5 * std::sqrt(dx * dx + dy * dy + dz * dz))) < reach;
                };
                std::vector<std::size_t> todo{nearest_texel(g, p)}, seen = todo;
                canyon[todo[0]] |= 2;
                while (!todo.empty()) {
                    const std::size_t t = todo.back();
                    todo.pop_back();
                    for (int k = 0; k < 8; k++) {
                        const std::size_t u = g.nb[t * 8 + std::size_t(k)];
                        if (!(canyon[u] & 2) && near(u))
                            canyon[u] |= 2, todo.push_back(u), seen.push_back(u);
                    }
                }
                for (std::size_t u : seen)
                    canyon[u] = 1;
            }
        }
    }
    if (in.basement && in.continents > 0) {
        // Pass 1 first: its relief before the crust's standing height is
        // taken, so isostasy holds up the old belts' broad roots; its rock
        // where the continents are.
        const Basement b = run_basement(in, plates.land, &carved);
        for (std::size_t t = 0; t < T; t++) {
            h[t] += b.relief_km[t];
            if (plates.land[t] > 0.5f) {
                state.rock[t] = b.state.rock[t];
                state.below[t] = b.state.below[t];
                state.top_km[t] = b.state.top_km[t];
                state.formed_myr[t] = b.state.formed_myr[t];
                state.regolith_km[t] = b.state.regolith_km[t];
            }
        }
    }
    std::vector<float> standing = broad_height(g, h, n);
    const std::vector<float> rain = rain_field(g, in.rain_strength, in.hadley_deg, in.noon_rain);
    const std::vector<float> erod = erodibility(n, in.seed, in.erodibility_contrast);
    // Craters older than the run land on its start, worn for their age before
    // it; those in the basement's epoch landed there (on the continents it
    // keeps); the rest land in their step.
    std::vector<float> lowered(T, 0.0f);   // the bedrock worn away over pass 2, km
    std::vector<float> buried(T, 0.0f);    // what was laid down over it, km
    const bool basement_ran = (in.basement && in.continents > 0) || lid_basement || plates_then;
    const double epoch_from = -(BASEMENT_SPAN_MYR + BASEMENT_GAP_MYR), epoch_to = -BASEMENT_GAP_MYR;
    std::vector<float> carved_delta(T, 0.0f);
    bool any_carved = false;
    for (const Carve &cv : in.carves) {
        if (cv.clock_myr >= 0 || (basement_ran && cv.clock_myr >= epoch_from && cv.clock_myr < epoch_to))
            continue;
        if (cv.clock_myr < state.formed_myr[nearest_texel(g, cv.c)])
            continue;   // older than the ground there: gone with what it lay on
        const double depth = cv.depth_km * std::exp(cv.clock_myr * in.rain_strength * PRE_WEAR);
        carved.push_back({cv.id, carve(g, h, carved_delta, state, cv, depth, cv.clock_myr), 0});   // its melt sheet dated by its own clock
        any_carved = true;
    }
    if (any_carved)
        compensate(g, standing, carved_delta);

    // (An icy crust keeps its rock, and its volcanoes, far below.)
    const std::vector<Seamount> trails = in.ice < 0.5 ? hotspot_trails(plates, g, in.seed, in.continents, in.gravity, SPAN_MYR)
                                                     : std::vector<Seamount>{};
    auto uplift = [&](double t, std::vector<float> *arc) {
        if (active <= 0) {   // no plates: no belts to lift, only a lid's plumes
            if (arc)
                arc->assign(T, 0.0f);
            return plumes_on ? plume_uplift(field, t, SPAN_MYR / STEPS) : std::vector<float>(T, 0.0f);
        }
        std::vector<float> u = tectonic_uplift(plates, windows, g, t, arc);
        for (float &v : u)
            v = float(v * active);
        hotspot_uplift(g, trails, t, SPAN_MYR / STEPS, SPAN_MYR, u);
        if (arc)
            for (float &v : *arc)
                v = float(v * active);
        return u;
    };
    const Tectonics tec{&plates, &windows, in.radius_km * M_PI / 2 / n};
    double sea = NO_SEA;
    const double dt = SPAN_MYR / STEPS;
    run(g, h, sediment, standing, rain, erod, in.water_km, highest, in.seed, STEPS, dt, sea, uplift, state, 0.0,
        in.continents > 0 ? &tec : nullptr, &in.carves, &carved, &lowered, &buried, in.land_ice);
    hotspot_basalt(g, trails, SPAN_MYR, state);
    if (plumes_on) {
        erupt(field, state, lid_from, SPAN_MYR, &h, n, canyon.empty() ? nullptr : &canyon);   // the volcanoes' lava and the plains around them
        for (std::size_t t = 0; t < T; t++)   // its first lava lies under later flows where the lid is repaved
            if (Rock(state.rock[t]) == Rock::Basalt)
                state.formed_myr[t] = std::max(state.formed_myr[t], float(oldest));
    }
    if (in.lid && in.contraction_km > 0)   // the cooled lid shrinks: scarps over the old ground
        contraction_scarps(g, state, in.contraction_km, in.radius_km, elastic_lid_km(in.heat, in.gravity, in.radius_km),
                           in.seed, SPAN_MYR - in.crust_formed_myr, &fractures);

    // Each carve's relief at the history's end, on the history's own grid:
    // the finer levels below add only detail under its texels.
    {
        std::unordered_map<uint64_t, const Carve *> by_id;
        for (const Carve &cv : in.carves)
            by_id[cv.id] = &cv;
        for (Carved &cd : carved)
            if (auto it = by_id.find(cd.id); it != by_id.end())
                cd.end_relief_km = crater_relief(g, h, *it->second);
    }

    History out;
    if (in.out_n > n) {
        // Each level adds ranges and valleys of its own size, and keeps the
        // history's world: its means over KEEP_TEXELS of the history's
        // texels are held to the history's. (Over one, they undid every
        // valley as wide as a texel or two: land as smooth at 20 km as at 80,
        // where Earth's is 2.5 times as steep.)
        const int kn = std::max(1, n / KEEP_TEXELS);
        const double coast = sea;   // where the history left it
        // Where nothing wears the ground, time would only heap it up.
        const double level_dt = dt * (in.rain_strength > 0 ? LEVEL_TIME : 1);
        std::vector<float> last = uplift(SPAN_MYR, nullptr), keep = standing, settled = h;
        int m = n;
        while (m < in.out_n) {
            const int next = std::min(m * 2, in.out_n);   // the last step lands on the output's size
            h = upsample_faces(h, m, next);
            sediment = upsample_faces(sediment, m, next);
            lowered = upsample_faces(lowered, m, next);
            buried = upsample_faces(buried, m, next);
            last = upsample_faces(last, m, next);
            keep = upsample_faces(keep, m, next);
            settled = upsample_faces(settled, m, next);
            state = resample_state(state, m, next);
            m = next;
            // Land and sea each keep their own means: put back by one between
            // them, what settled on a deep floor pushed the shore beside it
            // down and up again, block by block, into rows of false islands.
            std::vector<float> dry(settled.size());
            for (std::size_t t = 0; t < dry.size(); t++)
                dry[t] = double(settled[t]) > coast ? 1.0f : 0.0f;
            const std::vector<float> dry_share = downsample_faces(dry, m, kn);
            const Grid lg = make_grid(m, in.radius_km);
            const std::vector<float> lrain = rain_field(lg, in.rain_strength, in.hadley_deg, in.noon_rain);
            const std::vector<float> lerod = erodibility(m, in.seed, in.erodibility_contrast);
            std::vector<float> fixed = last;
            if (active > 0 && !plates.to_boundary_km.empty())
                into_ranges(lg, fixed, upsample_faces(plates.to_boundary_km, n, m), in.seed);
            // What it drifts from the history's means goes into the next part's
            // uplift, so rivers cut their beds to it as it moves. (Put back at a
            // stroke at the end, it bent them out of grade: they were as steep far
            // downstream as near their heads, where Earth's flatten.)
            const double part_myr = level_dt * n / m * CASCADE_STEPS / CASCADE_PARTS;
            for (int part = 0; part < CASCADE_PARTS; part++) {
                run(lg, h, sediment, keep, lrain, lerod, in.water_km, highest, in.seed + uint32_t(m + part), CASCADE_STEPS / CASCADE_PARTS, level_dt * n / m, sea,
                    [&](double, std::vector<float> *arc) {
                        if (arc)
                            arc->assign(fixed.size(), 0.0f);
                        return fixed;
                    },
                    state, SPAN_MYR - (CASCADE_PARTS - part) * part_myr, nullptr, nullptr, nullptr, nullptr, nullptr, in.land_ice, LEVEL_D_KM2_MYR);   // the recent past, ending at the present; the last moment's uplift, held: the plates rework nothing more
                for (const bool land : {true, false}) {
                    std::vector<float> moved(h.size()), share = dry_share;
                    for (std::size_t t = 0; t < h.size(); t++)
                        moved[t] = (dry[t] > 0.5f) == land ? h[t] - settled[t] : 0.0f;
                    moved = upsample_faces(downsample_faces(moved, m, kn), kn, m);
                    for (float &v : share)
                        v = land ? v : 1 - v;
                    share = upsample_faces(share, kn, m);
                    for (std::size_t t = 0; t < h.size(); t++)
                        if ((dry[t] > 0.5f) == land && share[t] > 1e-3f)
                            fixed[t] -= float(PUT_BACK * moved[t] / share[t] / part_myr);
                }
            }
        }
    } else if (in.out_n < n) {
        h = downsample_faces(h, n, in.out_n);
        sediment = downsample_faces(sediment, n, in.out_n);
        lowered = downsample_faces(lowered, n, in.out_n);
        buried = downsample_faces(buried, n, in.out_n);
        state = resample_state(state, n, in.out_n);
    }
    const Grid og = make_grid(in.out_n, in.radius_km);
    // The ice ages' glaciers come last (glacier.hpp): no river has had time to undo them.
    Seas seas = sea_levels(og, h, in.water_km, in.land_ice);
    if (seas.age.any() && in.rain_strength > 0) {
        const std::vector<float> hard = erodibility(in.out_n, in.seed, in.erodibility_contrast);
        // Ice that holds all the water still ends in the sea's basins.
        const double shore = seas.low > NO_SEA ? seas.low : seas.full;
        // The climate's heights are over the ground's usual level: the sea's, but
        // not the floor of the one pit that a few lakes' worth of water lies in.
        double wet_km2 = 0, all_km2 = 0, level = 0;
        for (std::size_t t = 0; t < h.size(); t++) {
            all_km2 += og.area_km2[t], wet_km2 += double(h[t]) < seas.full ? og.area_km2[t] : 0;
            level += og.area_km2[t] * std::max(double(h[t]), shore);
        }
        if (wet_km2 < POOLS_UNDER * all_km2) {
            const double over = level / all_km2 - shore;
            for (double &line : seas.age.line_km)
                line += over;
            for (double &k : seas.age.mean_k)
                k += seas.age.lapse_k_km * over;
        }
        Glaciers ice = glaciate(og, h, sediment, seas.age, shore,
                                erodibility_from_state(state, sediment, hard, SPAN_MYR, erodibility_norm(state, sediment, hard, h, shore, SPAN_MYR)),
                                in.water_km * 4 * M_PI * in.radius_km * in.radius_km);
        if (std::getenv("ECUMENE_ROCK_DEBUG"))
            std::fprintf(stderr, "rock: glaciers over %.3f of the land, %.0f thousand km3 dug, %.0f laid down\n", ice.ice_share, ice.dug_km3 / 1000, ice.laid_km3 / 1000);
        out.ice_share = ice.ice_share;
        if (ice.dug_km3 > 0) {
            for (std::size_t t = 0; t < h.size(); t++)
                wear(state, t, std::max(ice.dug_km[t] - sediment[t], 0.0f));
            seas = sea_levels(og, h, in.water_km, in.land_ice);
            out.ice_dug_km = std::move(ice.dug_km);
        }
    }
    out.sea_km = seas.now;
    out.river = rivers(og, h, rain_field(og, in.rain_strength, in.hadley_deg, in.noon_rain), out.sea_km, in.seed + 1);
    for (const Plume &p : plumes)
        out.vents.insert(out.vents.end(), p.vents.begin(), p.vents.end());
    out.fractures = std::move(fractures);
    out.carved = std::move(carved);
    out.lowered_km = std::move(lowered);
    out.buried_km = std::move(buried);
    out.height = std::move(h);
    out.sediment = std::move(sediment);
    for (float &f : state.formed_myr)
        f = float(SPAN_MYR - f);   // the clock's time to an age before the present
    out.state = std::move(state);
    return out;
}

}   // namespace ecumene::rock
