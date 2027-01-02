#include "rock/rocky.hpp"
#include "rock/impacts.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <numeric>
#include <unordered_map>
#include <queue>
#include <stdexcept>

#include "core/cube.hpp"
#include "core/derive.hpp"
#include "flow/giant.hpp"
#include "flow/look.hpp"
#include "core/conditions.hpp"
#include "rock/climate.hpp"
#include "rock/pools.hpp"
#include "rock/sand.hpp"
#include "rock/history.hpp"
#include "rock/state.hpp"
#include "rock/stamps.hpp"
#include "rock/locked_air.hpp"
#include "rock/weather.hpp"

namespace ecumene::rock {

constexpr double SALT_SEA_KM = 0.08;   // the old sea at rock.salt = 1, km over the world
constexpr double SAME_COASTS = 0.005;     // of the world: two seas whose cover differs by less make one climate
constexpr double SALT_BURIED_KM = 0.05;    // ground dug or raised by this much shows no salt (a crust is metres thick)
constexpr double GRANITE_WATER_KM = 0.1;   // water enough, over the world, to make a continent's light crust
constexpr double FLOWS_SHOW_MYR = 300, FLOWS_FADE_MYR = 100;   // lava shows this long, its darkness fading by this e-fold (weathering)
constexpr double FLOWS_DUST_MYR = 25;   // and by this one where the air is full of dust: it settles on lava and its sand scours it (Tharsis's young flows are among the brightest, dustiest ground on Mars; the time itself is ours)
constexpr double FLOWS_PER_MYR = 2, FLOW_KM2 = 3e4;   // flow fields a Myr on a world of Mars's size with Earth's heat now (as its cube: more melt, a thinner lid; Earth itself repaves its area in ~0.2 Gyr), and their size
constexpr double FLOWS_MAX = 3000;
constexpr double IO_FLOW_KM2 = 1.2e4, IO_FADE_MYR = 0.4;   // a volcanic moon's: ~8 % of it under flows that still show (Io: 28 % under flows, most old and undivided); how soon sulfur covers them is ours
constexpr double SALT_COVERED_GYR = 0.5;   // dust and gardening cover the salt by this e-fold (Mars's chlorides, ~3.5 Gyr old: ~640 of ~24 km2, 1e-4 of it, unseen from afar)

namespace detail {

std::vector<float> moisture_sea(const std::vector<float> &h, int n, double sea_km, double width_rad)
{
    std::vector<float> wet(h.size());
    for (std::size_t t = 0; t < h.size(); t++)
        wet[t] = double(h[t]) < sea_km ? 1.0f : 0.0f;
    return box_faces(wet, n, std::max(3, int(std::lround(width_rad * n / (M_PI / 2)))) | 1);
}

double level_holding(const std::vector<float> &h, const std::vector<double> &area, double water_km)
{
    double sphere = 0;
    for (double a : area)
        sphere += a;
    auto [lo_it, hi_it] = std::minmax_element(h.begin(), h.end());
    double lo = *lo_it, hi = *hi_it + water_km, want = water_km * sphere;
    for (int it = 0; it < 60; it++) {
        double mid = (lo + hi) / 2, held = 0;
        for (std::size_t t = 0; t < h.size(); t++)
            held += area[t] * std::max(0.0, mid - h[t]);
        (held < want ? lo : hi) = mid;
    }
    return (lo + hi) / 2;
}

// scipy's spline_filter along one periodic line ('grid-wrap'): the cubic
// B-spline coefficients that interpolate v, by the causal and anticausal
// recursions with pole sqrt(3) - 2, started from their periodic sums.
void prefilter(double *v, int n, int stride)
{
    const double z = std::sqrt(3.0) - 2;
    std::vector<double> y(static_cast<std::size_t>(n)), w(static_cast<std::size_t>(n));
    double s = 0, zk = 1;
    for (int k = 0; k < 40; k++, zk *= z)
        s += zk * v[std::size_t(((n - k % n) % n) * stride)];
    y[0] = s;
    for (int k = 1; k < n; k++)
        y[std::size_t(k)] = v[std::size_t(k * stride)] + z * y[std::size_t(k - 1)];
    s = 0, zk = 1;
    for (int k = 0; k < 40; k++, zk *= z)
        s += zk * y[std::size_t((n - 1 + k) % n)];
    w[std::size_t(n - 1)] = s;
    for (int k = n - 2; k >= 0; k--)
        w[std::size_t(k)] = y[std::size_t(k)] + z * w[std::size_t(k + 1)];
    for (int k = 0; k < n; k++)
        v[std::size_t(k * stride)] = -6 * z * w[std::size_t(k)];
}

}   // namespace detail

namespace {

using detail::prefilter;

// How rough a sea looks from far off: its waves are too small to see, so their
// slopes are its roughness. Their mean square grows with the wind (Cox and Munk
// 1954), and is alpha squared, alpha the roughness squared (Burley 2012).
double sea_roughness(double wind_ms) { return std::pow(0.003 + 0.00512 * std::clamp(wind_ms, 0.0, 20.0), 0.25); }

constexpr double PI = 3.14159265358979323846;
constexpr int LATTICE = 64;              // shaders/rock_noise.glsl
constexpr double CRATER_R0_KM = 10;      // N(>r) is rocky_planet.py's at this smallest crater
constexpr int MAX_CRATERS = 160000;      // rocky_planet.py's cap
constexpr double STATS_CRATER_KM = 20;   // the stats count craters at least this wide
constexpr double CRATER_REACH = 3.5;     // crater radii a crater can change (x < 3 with the rim's wobble)
constexpr uint32_t CRATER_THREADS = 64;  // shaders/rock_crater.comp
constexpr uint32_t MAX_GROUPS = 65535;   // workgroups in one dispatch
// Crater texels (box area, summed over a level) to queue in one submission. A
// whole-sphere basin is ~40 ms at 512 and four times that at 1024; 256 such
// dispatches in one submission ran past the driver's timeout (device lost).
constexpr double CRATER_WORK_PER_SUBMIT = 8.0e6;
constexpr int RAY_WAVES = 14;

// rocky_planet.py's PARAMS (6f601ac): default, realistic and wild ranges.
const std::vector<RockParam> PARAMS = {
    {"radius_km", 1700, 500, 3500, 200, 8000, true, false, true, "Size. Relief is real kilometres, so small worlds look rougher."},
    {"gravity", 1.6, 0.3, 4, 0.1, 12, true, false, true, "m/s^2. Weaker: larger craters stay simple bowls."},
    {"albedo", 0.12, 0.05, 0.4, 0.03, 0.9, true, false, true, "Mean albedo."},
    {"craters", 1, 0.5, 1, 0, 3, false, false, true, "The crater count over the impact flux's (1: as the flux gives)."},
    {"impact_rate", 1, 0.5, 2, 0, 10, false, false, true, "history.impact_rate: the impact flux over the Moon's."},
    {"surface_age_gyr", -1, -1, -1, -1, 13, false, false, true,
     "The surface's age where no history sets it, Gyr (-1: the body's age); craters only younger land on it."},
    {"age_gyr", 4.5, 4.5, 4.5, 0.01, 13, false, false, true, "body.age_gyr"},
    {"crater_slope", 2, 1.8, 2.2, 1.6, 2.6, false, false, true, "Size distribution, N(>D) ~ D^-this. Higher: more small craters."},
    {"largest_basin", 1500, 300, 2500, 100, 4000, true, false, true, "km across. Capped at a little over the radius."},
    {"degradation", 0.6, 0.3, 0.9, 0, 1, false, false, true, "How far age softens old craters."},
    {"roughness", 1, 0.5, 1.5, 0.05, 2.5, false, false, true, "Crust relief beneath the craters, km."},
    {"volcanism", 0.15, 0, 0.3, 0, 0.6, false, false, true, "Share of the world that lava fills."},
    {"flood_time", 0.6, 0.3, 0.85, 0.1, 0.95, false, false, true, "When, from 0 to 1 of the crater record. Late: lava with few craters on it."},
    {"mare_dark", 0.55, 0.2, 0.7, 0, 0.8, false, false, true, "How much darker lava is than the highlands."},
    {"rays", 0.24, 0.1, 0.3, 0, 0.5, true, false, true, "Rays and bright floors on craters younger than this share of 4.5 Gyr."},
    {"iron", 0.2, 0, 0.6, 0, 1, false, false, true, "Rock from grey to warm."},
    {"ice", 0, 0, 0, 0, 0.8, false, false, true, "Ice in the crust: craters dig up bright ice through a dark lag."},
    {"dichotomy", 0, 0, 0, 0, 1, false, false, true, "Low smooth plains over one hemisphere, km of drop / 4."},
    {"shields", 0, 0, 0, 0, 8, false, false, true,
     "Plumes under a lid: swells grown over time, shield volcanoes erupted on them, the crust cracked by their "
     "load. 0: none; ~5: Mars's volcanic load."},
    {"rift", 0, 0, 0, 0, 1, false, false, true,
     "How far a bulge's flank opens into a canyon where its load cracks the lid (0: none; never where it does not crack)."},
    {"contraction", 0, 0, 0, 0, 30, false, false, true,
     "km of radius lost as a lid world cooled, raising thrust scarps over its old surface (Mercury ~6)."},
    {"tessera", 0, 0, 0, 0, 0.3, false, false, true,
     "Share of an overturned lid's old, crumpled crust left standing above its plains (Venus ~0.08)."},
    {"dust", 0, 0, 0, 0, 1, false, false, true, "Bright dust on the heights and dark rock between; fills small craters."},
    {"rust", 0, 0, 0, 0, 1, false, false, true, "Oxidised dust, grey to red."},
    {"caps", 0, 0, 0, 0, 90, false, false, true, "Latitude of the polar caps; 0 none."},
    {"atmosphere", 0, 0, 0, 0, 1, false, false, false, "Brightness of a thin air in the lab; 0 airless."},
    {"valleys", 0, 0, 0, 0, 1, false, false, true, "Old river networks carved downhill through the highlands."},
    {"salt", 0, 0, 0, 0, 1, false, false, true, "Evaporite flats: the dried beds of old seas in the lowest basins, crusted with salt. How much water the old seas held, 0 to 1 (0.08 km over the world at 1)."},
    {"dried_gyr", 3.5, 0, 4, 0, 13, false, false, true,
     "How long ago those old seas dried, Gyr: what landed or erupted since lies over their salt, and dust buries it with time."},
    {"clouds", 0, 0, 0, 0, 1, false, false, true, "Thin ice cloud: streaks, polar hoods, and plumes behind tall volcanoes."},
    {"dust_storms", 0, 0, 0, 0, 4, false, true, true, "Regional dust storms, a tan cloud deck over part of the world."},
    {"sulfur", 0, 0, 0, 0, 1, false, false, true, "A tidally heated volcanic surface: yellow, white and orange sulfur compounds."},
    {"paterae", 0, 0, 0, 0, 600, false, true, true, "Dark volcanic calderas; some ringed by red plume fall."},
    {"lineae", 0, 0, 0, 0, 600, false, true, true, "Broad cracks in an ice shell over an ocean, along the tides' stress; about a hundred finer ones follow each."},
    {"ice_cracks", 0, 0, 0, 0, 200, false, true, true,
     "Great cracks across a sea that is frozen over, about a hundred finer ones to each; with them its pressure ridges, "
     "and bare blue ice where more goes to vapour than falls as snow. 0: smooth and white."},
    {"chaos", 0, 0, 0, 0, 1, false, false, true, "Mottled regions where the shell broke up."},
    // Ecumene's own, beyond rocky_planet.py: the ices of the outer worlds.
    {"nitrogen", 0, 0, 0, 0, 0.5, false, false, true,
     "Share of the world under a young, convecting nitrogen-ice sheet in the deepest basin (Pluto's Sputnik Planitia)."},
    {"cell_km", 30, 15, 50, 5, 200, true, false, true, "Size of the nitrogen sheet's convection cells, km."},
    {"metal", 0, 0, 0, 0, 1, false, false, true,
     "Share of the ground that is bare iron-nickel, as on a core stripped of its rock: bright and metallic, dust between. "
     "Default: from the density of a small airless body (none under 6.2 g/cm^3)."},
    {"film", 0, 0, 0, 0, 1, false, false, true,
     "A clear film a few hundred nanometres thick, coloured like oil on water, over bare metal, smooth ice, glass and seas. An artist's knob: no planet is known to show one."},
    {"tholins", 0, 0, 0, 0, 1, false, false, true,
     "Dark red-brown haze fallout over the low latitudes (Pluto's Cthulhu); fresh ice stays clean."},
    {"organics", 0, 0, 0, 0, 1, false, false, true,
     "Dust of brown organics fallen from a cold, reducing haze (Titan's dunes), in place of ground rock or ice."},
    {"continents", 0, 0, 0, 0, 1.5, false, false, true,
     "Plate tectonics: continental crust about 5 km above the ocean floors, raising ranges where plates meet."},
    {"erosion", 0, 0, 0, 0, 3, false, false, true,
     "Rivers cutting valleys down to the sea, with rain gathered along the drainage (needs water)."},
    {"erodibility_contrast", 0.5, 0.3, 0.7, 0, 1, false, false, true,
     "How much rock strength varies, at every scale: the rivers find the weak rock and carve structure from it."},
    // From the world's other tables (src/core/bake.cpp), not rock.* keys.
    {"water_km", 0, 0, 0, 0, 500, false, false, true, "composition.water"},
    {"insolation", 1, 0.3, 3, 0.0001, 5000, true, false, true, "star.insolation"},
    {"rotation_h", 24, 10, 100, 2, 6000, true, false, true, "body.rotation_hours"},
    {"atmosphere_bar", 0, 0, 0, 0, 1000, false, false, true, "composition.atmosphere_bar"},
    {"obliquity_deg", 23.44, 0, 40, 0, 180, false, false, true, "body.obliquity_deg"},
    {"season", -1, -1, -1, -1, 1, false, false, true, "body.season (-1: the year's mean)"},
    {"tidally_locked", 0, 0, 0, 0, 1, false, false, true, "body.tidally_locked"},
    {"star_temp_k", 5778, 2400, 12000, 2400, 15000, false, false, true, "star.spectral_type (effective K)"},
    {"basement_plates", 0, 0, 0, 0, 1, false, false, true, "the basement's regime is plates (derive's regime then)"},
    {"basement_continents", 0, 0, 0, 0, 1.5, false, false, true, "the basement's plate strength (derive's tectonics then)"},
    {"heat", 0.5, 0, 0, 0, 10, false, false, true, "the world's heat now, Earth = 1 (derive's heat_now): the lid's thickness"},
    {"daily_swing_k", 10, 0, 0, 0, 1000, false, false, true, "day to night at the equator, K (Conditions)"},
    {"year_days", 365.25, 0, 0, 1, 1e6, false, false, true, "the year, days (Spin)"},
    {"mean_k", -1, 0, 0, -1, 20000, false, false, true, "the mean surface temperature under the world's own air, K (core/air.hpp; -1: Earth's air at its pressure)"},
    {"lapse", -1, 0, 0, -1, 200, false, false, true, "colder with height, K a km, under its own air and gravity (-1: Earth's)"},
    {"eddy", 1, 0, 0, 0.1, 10, false, false, true, "the size of its weather systems over its radius, against Earth's (eddy_size in core/air.hpp)"},
    {"life", 1, 0, 0, 0, 1, false, false, true, "history.life: how far life covers what could bear it (derive's life)"},
    {"methane", 0, 0, 0, 0, 1, false, false, true, "1: the seas are methane, and temperatures are in water's degrees (core/air.hpp, methane_sea)"},
    {"ammonia", 0, 0, 0, 0, 1, false, false, true, "1: ammonia in the seas, and temperatures are in water's degrees (core/air.hpp, brine_shift_k)"},
    {"wind_ms", 0, 0, 0, 0, 1000, false, false, true, "a typical wind at the surface, m/s (Conditions; 0: no sand blows)"},
    {"air_kg_m3", 0, 0, 0, 0, 1000, false, false, true, "the density of the air at the surface (core/bake.cpp, its own pressure, gas and temperature)"},
    {"boiling_k", 373.15, 0, 0, 0, 1000, false, false, true, "water's boiling point at the surface, K; 0 no liquid (Conditions)"},
};

// SplitMix64, with a stream for each purpose.
class Rng {
  public:
    explicit Rng(uint64_t seed) : s_(seed) {}
    uint64_t next()
    {
        uint64_t z = (s_ += 0x9e3779b97f4a7c15ULL);
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        return z ^ (z >> 31);
    }
    double uniform() { return double(next() >> 11) * (1.0 / 9007199254740992.0); }
    double uniform(double a, double b) { return a + (b - a) * uniform(); }
    double normal()
    {
        double u = 1 - uniform(), v = uniform();
        return std::sqrt(-2 * std::log(u)) * std::cos(2 * PI * v);
    }

  private:
    uint64_t s_;
};

enum Stream : uint64_t { POLE = 1, LATTICE_STREAM, CRATER_SHELL, RAY_STREAM, SHIELDS_UNUSED, RIFT_UNUSED, VALLEYS, CALDERAS, LINEAE, CLOUDS, LAVA_FLOWS, WEATHER, WORN_GROUND, SEA_ICE, CYCLONES };

uint64_t stream(uint32_t seed, uint64_t purpose, uint64_t index = 0)
{
    Rng r(0x726f636b79ULL ^ (uint64_t(seed) << 24) ^ (purpose * 0xd1b54a32d192ed03ULL) ^ (index * 0x8cb92ba72f3d8dd7ULL));
    r.next();
    return r.next();
}

Vec3 normalized(const Vec3 &v)
{
    double l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return {v.x / l, v.y / l, v.z / l};
}
double dot(const Vec3 &a, const Vec3 &b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

// Below this mean temperature heat leaves the ground as it is
// (rock_surface.comp darkens from 500 K, melts from 1150 K locally).
constexpr double HEAT_FROM_K = 450;
constexpr double LAVA_CRUST_ALBEDO = 0.035;   // fresh basaltic glass
constexpr double SOIL_ROCK_ALBEDO = 0.13;     // the rock.albedo whose soils are Earth's
constexpr double ICE_LOOK_ALBEDO = 0.7;      // snow ~0.8, sea ice ~0.6 (the model's ice 0.6 mixes in bare patches)

// An albedo cube's mean luminance by solid angle (flow::apply_look's).
double mean_luminance(const std::vector<float> &rgba, int n)
{
    double sum = 0, total = 0;
    for (int f = 0, t = 0; f < 6; f++)
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++, t++) {
                const float *c = &rgba[std::size_t(t) * 4];
                double a = cube_texel_solid_angle(i, j, n);
                sum += a * (0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2]);
                total += a;
            }
    return sum / total;
}

double smooth01(double x)
{
    x = std::clamp(x, 0.0, 1.0);
    return x * x * (3 - 2 * x);
}

// Noise's lattice: standard normals, prefiltered along each axis.
std::vector<float> make_lattice(uint32_t seed)
{
    const int n = LATTICE;
    std::vector<double> g(std::size_t(n) * n * n);
    Rng rng(stream(seed, LATTICE_STREAM));
    for (double &x : g)
        x = rng.normal();
    for (int a = 0; a < n; a++)   // along z, then y, then x: each axis whole before the next
        for (int b = 0; b < n; b++)
            prefilter(&g[std::size_t((a * n + b) * n)], n, 1);
    for (int a = 0; a < n; a++)
        for (int b = 0; b < n; b++)
            prefilter(&g[std::size_t(a * n * n + b)], n, n);
    for (int a = 0; a < n; a++)
        for (int b = 0; b < n; b++)
            prefilter(&g[std::size_t(a * n + b)], n, n * n);
    return std::vector<float>(g.begin(), g.end());
}

// shaders/rock_cap.glsl's face_axis, face_plane and cap_box.
Vec3 face_axis(int f)
{
    double s = (f & 1) == 0 ? 1.0 : -1.0;
    return f < 2 ? Vec3{s, 0, 0} : f < 4 ? Vec3{0, s, 0} : Vec3{0, 0, s};
}

void face_plane(int f, const Vec3 &v, double &sc, double &tc)
{
    switch (f) {
    case 0: sc = -v.z / v.x, tc = -v.y / v.x; break;
    case 1: sc = v.z / -v.x, tc = -v.y / -v.x; break;
    case 2: sc = v.x / v.y, tc = v.z / v.y; break;
    case 3: sc = v.x / -v.y, tc = -v.z / -v.y; break;
    case 4: sc = v.x / v.z, tc = -v.y / v.z; break;
    default: sc = -v.x / -v.z, tc = -v.y / -v.z; break;
    }
}

std::array<int, 4> cap_box(int f, const Vec3 &c, double reach, int n)
{
    double ca = dot(c, face_axis(f));
    if (std::acos(std::clamp(ca, -1.0, 1.0)) - 0.9553 > reach)
        return {0, 0, 0, 0};
    if (ca > 0.2 && reach < 0.8) {
        double sc, tc;
        face_plane(f, c, sc, tc);
        double a = std::atan(sc) / (PI / 4), b = std::atan(tc) / (PI / 4);
        double k = std::abs(a) <= 1 && std::abs(b) <= 1 ? 1.6 : 2.5;
        double half = reach / (PI / 4) * k * 0.5 * n + 2;
        double ca_ = (a * 0.5 + 0.5) * n, cb = (b * 0.5 + 0.5) * n;
        return {std::clamp(int(std::floor(ca_ - half)), 0, n), std::clamp(int(std::floor(cb - half)), 0, n),
                std::clamp(int(std::ceil(ca_ + half)), 0, n), std::clamp(int(std::ceil(cb + half)), 0, n)};
    }
    return {0, 0, n, n};
}

double angle_between(const Vec3 &a, const Vec3 &b)
{
    Vec3 d{a.x - b.x, a.y - b.y, a.z - b.z};
    return 2 * std::asin(std::min(1.0, 0.5 * std::sqrt(dot(d, d))));
}

// The id a test's own carve carries: no crater's (a shell index stays far below).
constexpr uint64_t TEST_CARVE = 1ull << 62;

struct Crater {
    Vec3 c;
    double radius = 0;      // km
    double age_myr = 0;     // before the present
    double wear = 0;        // 0 fresh to 1 gone
    uint64_t id = 0;        // shell << 32 | index in the shell (x8, + fragment): the same at every bake size
    bool cluster = false;   // a fragment of an impactor the air broke up
    double luck = 0;        // its draw against the air's (and the sea's) filter
    double soft = 0;        // its target: 1 soft beds or regolith, 0 hard rock
    double relax = 0;       // an icy crust's flow, 0 to 1 (old, warm craters toward palimpsests)
};

struct CraterInputs {
    double R = 1737, rate = 1, density = 1, slope = 2, largest_km = 1500, exposure_gyr = 4.5, system_gyr = 4.5, smallest_air_km = 0;
    uint32_t seed = 1;
};

constexpr int MAX_RECORD = 400000;   // the CPU record (stats reach 20 km): its smallest rises past this

// The crater record: shells of radius from the largest basin down, each with
// its own random stream and the count the flux gives it (impacts.hpp), so the
// craters above any radius do not depend on the smallest one drawn. Every
// crater down to `rmin_record` (km, radius); `*smallest_drawn` is raised from
// `rmin_drawn` until at most MAX_CRATERS lie above it. Ages from the flux over
// the surface's visible exposure; the air lets through a share by size, and
// breaks the smaller ones it lets through into clusters.
std::vector<Crater> crater_record(const CraterInputs &in, double rmin_drawn, double rmin_record, double *smallest_drawn)
{
    std::vector<Crater> out;
    const double R = in.R, slope = in.slope, rmax = std::min(in.largest_km, 2.4 * R) / 2;
    const double exposure = effective_exposure_gyr(in.exposure_gyr, in.rate, in.system_gyr);
    const double per1 = std::min(std::max(in.rate, 0.0) * n1_exposed_per_km2(in.exposure_gyr, in.system_gyr),
                                 saturation_n1_per_km2()) *
                        std::max(in.density, 0.0);
    const double area = 4 * PI * R * R;
    auto N = [&](double r) { return area * per1 * std::pow(2 * r, -slope); };
    auto above = [&](double r) { return std::max(0.0, N(r) - N(rmax)); };
    auto raise = [&](double rmin, double cap) {
        if (above(rmin) <= cap)
            return rmin;
        double lo = rmin, hi = rmax;
        for (int i = 0; i < 60; i++) {
            double mid = std::sqrt(lo * hi);
            (above(mid) > cap ? lo : hi) = mid;
        }
        return hi;
    };
    rmin_drawn = raise(rmin_drawn, MAX_CRATERS);
    rmin_record = raise(std::min(rmin_record, rmin_drawn), 0.98 * MAX_RECORD);   // room for the draw's scatter
    *smallest_drawn = rmin_drawn;
    if (per1 <= 0 || rmin_record >= rmax)
        return out;
    for (uint64_t j = 0;; j++) {
        double hi = rmax / std::pow(2.0, double(j)), lo = hi / 2;
        if (hi <= rmin_record)
            break;
        Rng rng(stream(in.seed, CRATER_SHELL, j));
        double expect = above(lo) - above(hi);
        double whole = std::floor(expect);
        long count = long(whole) + (rng.uniform() < expect - whole ? 1 : 0);
        double hs = std::pow(hi, -slope), ls = std::pow(lo, -slope);
        for (long k = 0; k < count; k++) {
            Crater cr;
            cr.radius = std::pow(hs + rng.uniform() * (ls - hs), -1 / slope);
            double x = rng.normal(), y = rng.normal(), z = rng.normal();
            cr.c = normalized({x, y, z});
            cr.age_myr = sample_age_myr(rng.uniform(), exposure, in.system_gyr);
            const double through = rng.uniform(), parts = rng.uniform();
            cr.id = (j << 32) | (uint64_t(k) << 3);
            cr.luck = through;
            if (through >= air_survival_share(2 * cr.radius, in.smallest_air_km) || cr.radius < rmin_record)
                continue;
            if (2 * cr.radius < std::sqrt(BREAKUP_SPAN) * in.smallest_air_km) {
                // Broken up: 3 to 6 pieces, scattered within twice the radius.
                const int pieces = 3 + int(parts * 4);
                Rng frag(stream(in.seed, CRATER_SHELL, cr.id | 0x8000000000000000ull));
                for (int f = 0; f < pieces; f++) {
                    Crater p = cr;
                    p.radius = cr.radius / std::sqrt(double(pieces));
                    const Vec3 off = normalized({frag.normal(), frag.normal(), frag.normal()});
                    const double reach = 2 * cr.radius / R * frag.uniform();
                    p.c = normalized({cr.c.x + off.x * reach, cr.c.y + off.y * reach, cr.c.z + off.z * reach});
                    p.id = cr.id | uint64_t(f + 1);
                    p.cluster = true;
                    if (p.radius >= rmin_record)
                        out.push_back(p);
                }
                continue;
            }
            out.push_back(cr);
        }
    }
    // Oldest first.
    std::sort(out.begin(), out.end(), [](const Crater &a, const Crater &b) {
        return a.age_myr != b.age_myr ? a.age_myr > b.age_myr : a.id < b.id;
    });
    return out;
}

// Each texel's solid angle, all six faces.
std::vector<double> solid_angles(int n)
{
    std::vector<double> area;
    area.reserve(std::size_t(6) * std::size_t(n) * std::size_t(n));
    for (int f = 0; f < 6; f++)
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++)
                area.push_back(cube_texel_solid_angle(i, j, n));
    return area;
}

// The texel of a one-channel grid a direction falls in.
std::size_t texel_of(const Vec3 &d, int n)
{
    FacePoint p = cube_face_point(d);
    int i = std::clamp(int((p.a * 0.5 + 0.5) * n), 0, n - 1), j = std::clamp(int((p.b * 0.5 + 0.5) * n), 0, n - 1);
    return (std::size_t(p.face) * std::size_t(n) + std::size_t(j)) * std::size_t(n) + std::size_t(i);
}

// The texel across a cube grid's edge k (0..3: +i, -i, +j, -j) from t, on
// through the next face past an edge.
std::size_t texel_step(std::size_t t, int k, int n)
{
    const int f = int(t / std::size_t(n * n)), j = int(t / std::size_t(n)) % n, i = int(t % std::size_t(n));
    const int di[4] = {1, -1, 0, 0}, dj[4] = {0, 0, 1, -1};
    const int a = i + di[k], b = j + dj[k];
    if (a >= 0 && a < n && b >= 0 && b < n)
        return (std::size_t(f) * std::size_t(n) + std::size_t(b)) * std::size_t(n) + std::size_t(a);
    return texel_of(cube_texel_direction(f, a, b, n), n);
}

constexpr float NO_LAKE = -1e30f;

// Lakes in closed craters: each crater given is filled to its own spill point
// (a priority flood inward from a ring just past its rim crest: a crater in a
// higher enclosure holds water to its rim, not to the enclosure's level),
// and holds water inside its rim where the fill stands above the ground and
// the sea. Returns each texel's lake surface (km), NO_LAKE where there is
// none, and counts the craters holding one.
std::vector<float> crater_lakes(const std::vector<float> &h, int n, double R, const std::vector<const Crater *> &basins,
                                double sea_km, int *lakes)
{
    std::vector<float> lake(h.size(), NO_LAKE);
    std::vector<int> mark(h.size(), -1);   // the basin whose region a texel was last put in
    std::vector<float> level(h.size(), 0.0f);
    using Entry = std::pair<float, uint32_t>;
    *lakes = 0;
    for (std::size_t b = 0; b < basins.size(); b++) {
        const Crater &cr = *basins[b];
        const double reach = std::cos(std::min(cr.radius / R + 1.5 * PI / 2 / n, PI)), rim = std::cos(cr.radius / R);
        auto dot_c = [&](std::size_t t) {
            const int f = int(t / std::size_t(n * n)), j = int(t / std::size_t(n)) % n, i = int(t % std::size_t(n));
            const Vec3 d = cube_texel_direction(f, i, j, n);
            return d.x * cr.c.x + d.y * cr.c.y + d.z * cr.c.z;
        };
        // The region: the texels within reach, found outward from the centre.
        std::vector<std::size_t> region{texel_of(cr.c, n)};
        mark[region[0]] = int(b);
        for (std::size_t q = 0; q < region.size(); q++)
            for (int k = 0; k < 4; k++) {
                const std::size_t u = texel_step(region[q], k, n);
                if (mark[u] != int(b) && dot_c(u) >= reach)
                    mark[u] = int(b), region.push_back(u);
            }
        // Its edge drains outward; the flood climbs inward from it.
        std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> front;
        std::vector<char> done(region.size(), 0);
        std::vector<std::pair<std::size_t, uint32_t>> where(region.size());
        for (std::size_t q = 0; q < region.size(); q++)
            where[q] = {region[q], uint32_t(q)};
        std::sort(where.begin(), where.end());
        auto index_of = [&](std::size_t t) {
            auto it = std::lower_bound(where.begin(), where.end(), std::make_pair(t, uint32_t(0)));
            return it->second;
        };
        for (std::size_t q = 0; q < region.size(); q++) {
            bool edge = false;
            for (int k = 0; k < 4 && !edge; k++)
                edge = mark[texel_step(region[q], k, n)] != int(b);
            if (edge) {
                done[q] = 1, level[region[q]] = h[region[q]];
                front.push({h[region[q]], uint32_t(q)});
            }
        }
        while (!front.empty()) {
            const Entry e = front.top();
            front.pop();
            const std::size_t t = region[e.second];
            for (int k = 0; k < 4; k++) {
                const std::size_t u = texel_step(t, k, n);
                if (mark[u] != int(b))
                    continue;
                const uint32_t qu = index_of(u);
                if (done[qu])
                    continue;
                done[qu] = 1;
                level[u] = std::max(h[u], e.first);
                front.push({level[u], qu});
            }
        }
        bool any = false;
        for (std::size_t t : region)
            if (level[t] > h[t] + 1e-4f && double(level[t]) > sea_km && dot_c(t) >= rim) {
                lake[t] = std::max(lake[t], level[t]);
                any = true;
            }
        *lakes += any;
    }
    return lake;
}

}   // namespace

namespace detail {

std::vector<float> old_sea_depth(const std::vector<float> &h, const std::vector<float> &broad,
                                 const std::vector<double> &area, int n, double water_km)
{
    using Entry = std::pair<float, uint32_t>;   // (height, texel): the lowest shore first
    std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> shore;
    std::vector<uint8_t> seen(h.size(), 0);
    std::vector<uint32_t> under;
    double sphere = 0;
    for (double a : area)
        sphere += a;
    const uint32_t start = uint32_t(std::min_element(broad.begin(), broad.end()) - broad.begin());
    shore.push({h[start], start});
    seen[start] = 1;
    // The level rises with the lowest shore; past a pass, lower ground beyond
    // it fills before it rises again. held: the water under it so far.
    double level = h[start], held = 0, wet = 0;
    const double want = water_km * sphere;
    while (!shore.empty()) {
        const auto [height, t] = shore.top();
        if (height > level) {
            const double more = (height - level) * wet;
            if (held + more >= want) {
                level += (want - held) / wet;
                held = want;
                break;
            }
            held += more;
            level = height;
        }
        shore.pop();
        under.push_back(t);
        held += (level - height) * area[t];
        wet += area[t];
        if (held >= want)
            break;
        const int f = int(t / uint32_t(n * n)), j = int(t / uint32_t(n)) % n, i = int(t % uint32_t(n));
        const int di[4] = {1, -1, 0, 0}, dj[4] = {0, 0, 1, -1};
        for (int k = 0; k < 4; k++) {
            const int a = i + di[k], b = j + dj[k];
            const std::size_t u = a >= 0 && a < n && b >= 0 && b < n
                                      ? (std::size_t(f) * std::size_t(n) + std::size_t(b)) * std::size_t(n) + std::size_t(a)
                                      : texel_of(cube_texel_direction(f, a, b, n), n);
            if (!seen[u]) {
                seen[u] = 1;
                shore.push({h[u], uint32_t(u)});
            }
        }
    }
    std::vector<float> depth(h.size(), 0.0f);
    for (uint32_t t : under)
        depth[t] = float(std::max(level - h[t], 0.0));
    return depth;
}

std::vector<float> crater_lake(const std::vector<float> &h, int n, double R, const Vec3 &c, double radius_km,
                               double sea_km)
{
    Crater cr;
    cr.c = c;
    cr.radius = radius_km;
    int lakes = 0;
    return crater_lakes(h, n, R, {&cr}, sea_km, &lakes);
}
}   // namespace detail

namespace {

// Puts each crater of a run in the first level after every earlier crater
// whose reach shares a cell with its own; returns the craters' indices,
// level by level (in history order within a level), and the levels' sizes.
void schedule(const std::vector<Crater> &craters, const std::vector<int> &run, double R, int size, bool serial,
              std::vector<uint32_t> &order, std::vector<uint32_t> &level_sizes)
{
    if (serial) {
        for (int k : run)
            order.push_back(uint32_t(k)), level_sizes.push_back(1);
        return;
    }
    const int M = std::clamp(size / 8, 8, 128);
    const double pad = (PI / 2) / M;
    std::vector<int> cell(std::size_t(6) * M * M, 0);
    std::vector<int> level(run.size());
    std::vector<std::size_t> covered;
    int levels = 0;
    for (std::size_t k = 0; k < run.size(); k++) {
        const Crater &cr = craters[std::size_t(run[k])];
        double reach = CRATER_REACH * cr.radius / R + pad;
        covered.clear();
        int top = 0;
        for (int f = 0; f < 6; f++) {
            std::array<int, 4> b = cap_box(f, cr.c, reach, M);
            for (int j = b[1]; j < b[3]; j++)
                for (int i = b[0]; i < b[2]; i++)
                    if (angle_between(cube_texel_direction(f, i, j, M), cr.c) < reach) {
                        std::size_t t = (std::size_t(f) * M + std::size_t(j)) * M + std::size_t(i);
                        covered.push_back(t);
                        top = std::max(top, cell[t]);
                    }
        }
        level[k] = top + 1;
        levels = std::max(levels, top + 1);
        for (std::size_t t : covered)
            cell[t] = top + 1;
    }
    std::size_t start = order.size();
    for (int l = 1; l <= levels; l++) {
        uint32_t n = 0;
        for (std::size_t k = 0; k < run.size(); k++)
            if (level[k] == l)
                order.push_back(uint32_t(run[k])), ++n;
        level_sizes.push_back(n);
    }
    (void)start;
}

double quantile(std::vector<float> v, double q)
{
    if (v.empty())
        return 0;
    std::size_t k = std::size_t(std::clamp(q, 0.0, 1.0) * double(v.size() - 1));
    std::nth_element(v.begin(), v.begin() + std::ptrdiff_t(k), v.end());
    return v[k];
}

}   // namespace

namespace detail {

// Under a sea the floor sinks as lava loads it (Airy: basalt for water, over
// mantle, which came up from under it). The crust bends broadly: the lava's own
// surface stays level. The flood is billions of years old and the rivers have cut
// to the sea it left ever since, so the floor goes down until the sea holds the
// same water at the level they knew: left higher, it drowned all their valleys.
void settle_sea_lava(std::vector<float> &h, const std::vector<float> &bare, const std::vector<double> &area, int n, double R,
                     double sea_km)
{
    constexpr double BEND_KM = 400;
    std::vector<float> laid(h.size());
    double held = 0;
    for (std::size_t t = 0; t < h.size(); t++) {
        const double depth = sea_km - double(bare[t]);
        laid[t] = depth > 0 ? std::max(h[t] - bare[t], 0.0f) : 0.0f;
        held += area[t] * std::max(depth, 0.0);
    }
    const int wide = std::max(3, int(std::lround(BEND_KM / R * n / (PI / 2)))) | 1;
    laid = box_faces(laid, n, wide);
    double low = 0, high = 3;   // of the lava's thickness (Airy alone gives 0.82)
    for (int k = 0; k < 24; k++) {
        const double sink = 0.5 * (low + high);
        double room = 0;
        for (std::size_t t = 0; t < h.size(); t++)
            room += area[t] * std::max(sea_km - double(h[t]) + (double(bare[t]) < sea_km ? sink * laid[t] : 0.0), 0.0);
        (room < held ? low : high) = sink;
    }
    for (std::size_t t = 0; t < h.size(); t++)
        if (double(bare[t]) < sea_km)
            h[t] = float(h[t] - low * laid[t]);
}

// World.flood: lava rises through the broad lows of the great basins, up to
// `volcanism` of the world; with `dichotomy`, the lowlands become a plain.
// `buried`, when given: where the flood or the plain covers the ground (0 to 1).
void flood(std::vector<float> &h, std::vector<float> &marks, const std::vector<float> &more,
           const std::vector<float> &noise, int n, double volcanism, double dichotomy,
           std::vector<float> *buried)
{
    if (buried)
        buried->assign(h.size(), 0.0f);
    const std::size_t texels = h.size();
    double mean = 0, var = 0;
    for (float x : h)
        mean += x;
    mean /= double(texels);
    for (float x : h)
        var += (x - mean) * (x - mean);
    double sd = std::sqrt(var / double(texels));
    // Lava rises where a great basin has thinned the crust, so the ground is
    // judged over a basin's width (18 degrees, 550 km on the Moon): a crater, however
    // deep, is not one, and stays dry unless it lies within a basin's reach.
    std::vector<float> broad = box_faces(h, n, std::max(5, n / 5) | 1);
    for (std::size_t t = 0; t < texels; t++)
        broad[t] += float(0.2 * sd * noise[t * 4]);
    // Out of the deepest of them it stands to one level, and floods all it can
    // run to over passes lower than that: the ground alone draws its shores. It
    // laps round hills and rims, runs up valleys and into breached craters, and
    // leaves high ground islands. (Bounded by the basins' reach instead, plains
    // ended in smooth round blobs.)
    const double level = quantile(broad, 0.5 * volcanism);
    const int c = std::min(n, 256);   // the passes; the shores are drawn at the map's own size
    const std::vector<float> ground = downsample_faces(h, n, c), wide = downsample_faces(broad, n, c);
    std::vector<float> pass(ground.size(), 1e9f);   // the lowest level at which lava gets there
    {
        using Entry = std::pair<float, uint32_t>;
        std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> shore;
        for (std::size_t t = 0; t < ground.size(); t++)
            if (wide[t] <= level)
                pass[t] = ground[t], shore.push({pass[t], uint32_t(t)});
        while (!shore.empty()) {
            const auto [at, t] = shore.top();
            shore.pop();
            if (at > pass[t])
                continue;
            const int f = int(t / uint32_t(c * c)), y = int(t / uint32_t(c)) % c, x = int(t % uint32_t(c));
            const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
            for (int k = 0; k < 4; k++) {
                const int a = x + dx[k], b = y + dy[k];
                const std::size_t u = a >= 0 && a < c && b >= 0 && b < c
                                          ? (std::size_t(f) * std::size_t(c) + std::size_t(b)) * std::size_t(c) + std::size_t(a)
                                          : texel_of(cube_texel_direction(f, a, b, c), c);
                if (const float over = std::max(at, ground[u]); over < pass[u])
                    pass[u] = over, shore.push({over, uint32_t(u)});
            }
        }
        for (float &v : pass)
            v = std::min(v, 1e3f);
        pass = upsample_faces(pass, c, n);
    }
    auto lava_at = [&](std::size_t t, double low) {
        return smooth01((low - pass[t]) / 0.25 + 0.5) * smooth01((low - h[t]) / 0.25 + 0.5);
    };
    // It rises until it covers its share: a little lies in the bowls of craters,
    // much drowns their rims and joins into broad plains.
    double low = *std::min_element(h.begin(), h.end()) - 1, top = *std::max_element(h.begin(), h.end()) + 2;
    for (int k = 0; k < 24; k++) {
        const double mid = 0.5 * (low + top);
        double covered = 0;
        for (std::size_t t = 0; t < texels; t++)
            covered += lava_at(t, mid);
        (covered < volcanism * double(texels) ? low : top) = mid;
    }
    for (std::size_t t = 0; t < texels; t++) {
        const double lava = lava_at(t, low);
        h[t] = float(h[t] * (1 - lava) + (low + noise[t * 4 + 1]) * lava);
        marks[t * 4] = float(std::max(double(marks[t * 4]), lava));
        if (buried)
            (*buried)[t] = float(lava);
    }
    if (dichotomy > 0) {   // lowlands buried under sediment and lava, a nearly flat plain
        std::vector<float> plain = box_faces(h, n, std::max(5, n / 30) | 1);
        for (std::size_t t = 0; t < texels; t++) {
            double w = 0.9 * more[t * 4 + 2];
            h[t] = float(h[t] * (1 - w) + plain[t] * w);
            if (buried)
                (*buried)[t] = std::max((*buried)[t], float(w / 0.9));
        }
    }
}

}   // namespace detail

const std::vector<RockParam> &rock_params() { return PARAMS; }

Seasons seasons(double obliquity_deg, double season, double hadley_deg)
{
    // The year's mean sunlight by latitude has a P2 part proportional to
    // 3 cos^2(tilt) - 1 (Ward 1974; North 1975's s2): the climate's
    // equator-to-pole contrast scales with it, from Earth's tilt.
    const double e = obliquity_deg * PI / 180, earth = EARTH_OBLIQUITY_DEG * PI / 180;
    Seasons s;
    s.tilt = (3 * std::cos(e) * std::cos(e) - 1) / (3 * std::cos(earth) * std::cos(earth) - 1);
    if (season >= 0) {
        // How far from the mean the season is, in units of Earth's: the
        // swing grows with sin(tilt); 0 is the height of the northern summer.
        s.on = 1;
        s.season = std::cos(2 * PI * season) * std::min(std::sin(e) / std::sin(earth), 2.5);
        // The rain belt follows the sun, about a third of the tilt (Earth's
        // ITCZ: ~8 degrees), held well inside the Hadley cell.
        // Past 90 the sun climbs as far as at 180 - tilt (the swing above is by sin).
        const double reach = std::min(std::abs(obliquity_deg), 180 - std::abs(obliquity_deg));
        s.shift = std::clamp(0.35 * reach * std::cos(2 * PI * season), -0.6 * hadley_deg, 0.6 * hadley_deg);
    }
    return s;
}

namespace {

// The climate model's input from a world's keys (`d` reads one); the land is the caller's.
template <typename Key> ClimateInput climate_input_of(const Key &d, double tmean, double hadley)
{
    ClimateInput ci;
    ci.insolation = d("insolation");
    ci.obliquity_deg = d("obliquity_deg");
    ci.rotation_h = d("rotation_h");
    ci.atmosphere_bar = d("atmosphere_bar");
    ci.gravity = d("gravity");
    ci.mean_k = tmean;
    ci.hadley_deg = hadley;
    ci.water_km = d("water_km");
    ci.daily_swing_k = d("daily_swing_k");
    ci.year_days = d("year_days");
    ci.slow = rain_freedom(d("rotation_h"), d("radius_km"));
    return ci;
}

}   // namespace

double model_mean_k(const RockyDescription &desc)
{
    auto d = [&](const char *k) {
        auto it = desc.values.find(k);
        if (it != desc.values.end())
            return it->second;
        for (const RockParam &p : PARAMS)
            if (std::string(p.key) == k)
                return p.value;
        throw std::logic_error(std::string("no rocky parameter ") + k);
    };
    const double tmean = d("mean_k") > 0 ? d("mean_k") : mean_surface_k(d("insolation"), d("atmosphere_bar"));
    if (!(climate_weight(weather_km(d("water_km"), d("methane") > 0.5), tmean) > 0 && d("tidally_locked") < 0.5))
        return 0;
    ClimateInput ci = climate_input_of(d, tmean, hadley_edge_deg(d("rotation_h"), d("insolation")));
    ci.land.assign(CLIMATE_BANDS, 0.3);   // Earth's share, evenly: the land's ice reflects (an all-sea run read 20 K warm)
    return run_climate(ci).global_mean_k;
}

// The land's share of each cell of the climate's map.
static std::vector<float> map_land(const std::vector<float> &h, int n, double sea)
{
    constexpr int M = CLIMATE_MAP_N;
    std::vector<float> out(std::size_t(6) * M * M);
    for (int f = 0; f < 6; f++)
        for (int y = 0; y < M; y++)
            for (int x = 0; x < M; x++) {
                const int x0 = x * n / M, y0 = y * n / M, x1 = std::max((x + 1) * n / M, x0 + 1), y1 = std::max((y + 1) * n / M, y0 + 1);
                int dry = 0;
                for (int j = y0; j < y1; j++)
                    for (int i = x0; i < x1; i++)
                        dry += double(h[(std::size_t(f) * n + j) * n + i]) >= sea;
                out[(std::size_t(f) * M + y) * M + x] = float(dry) / float((x1 - x0) * (y1 - y0));
            }
    return out;
}

BakedWorld bake_rocky(Device &device, const RockyDescription &desc, int size, RockyStats *stats, bool keep_state,
                      History *held)
{
    auto d = [&](const char *k) {
        auto it = desc.values.find(k);
        if (it != desc.values.end())
            return it->second;
        for (const RockParam &p : PARAMS)
            if (std::string(p.key) == k)
                return p.value;
        throw std::logic_error(std::string("no rocky parameter ") + k);
    };
    const int n = size;
    const std::size_t texels = std::size_t(6) * std::size_t(n) * std::size_t(n);
    const double R = d("radius_km");
    RockyStats st;

    Buffer lattice(device, std::size_t(LATTICE) * LATTICE * LATTICE * sizeof(float));
    lattice.upload(make_lattice(desc.seed));
    Buffer height(device, texels * sizeof(float)), marks(device, texels * 16), more(device, texels * 16),
        noise(device, texels * 16), climate_buf(device, texels * 16);
    {
        std::vector<float> calm(texels * 4, 0.0f);   // no sea: no currents (rock_moisture.comp)
        for (std::size_t t = 0; t < texels; t++)
            calm[t * 4 + 1] = 1.0f;
        climate_buf.upload(calm);
    }

    // The climate, which the history's rain needs.
    const double tmean = d("mean_k") > 0 ? d("mean_k") : mean_surface_k(d("insolation"), d("atmosphere_bar"));
    const double climate = climate_weight(weather_km(d("water_km"), d("methane") > 0.5), tmean);
    const double hadley = hadley_edge_deg(d("rotation_h"), d("insolation"));
    LockedAir noon;   // a locked world's steady wind, and the rain it brings
    if (d("tidally_locked") > 0.5)
        noon = locked_air({R, d("rotation_h"), d("insolation"), d("atmosphere_bar")}, 64);
    // A lid world runs it too, dry or not, for its own processes (plumes,
    // contraction, tessera).
    const bool lid = d("continents") <= 0;
    const bool history_on = (d("erosion") > 0 && climate > 0) || d("continents") > 0 ||
                            (lid && (d("shields") > 0 || d("contraction") > 0 || d("tessera") > 0));
    st.history_ran = history_on;
    // The climate model runs on wet worlds that turn (a locked world's day and
    // night are rock_surface.comp's own).
    const bool model_on = climate > 0 && d("tidally_locked") < 0.5;
    auto climate_input = [&] { return climate_input_of(d, tmean, hadley); };
    constexpr int TABLE_ROWS = CLIMATE_STEPS + 2;   // the steps, then (mean, ice, rain, demand), (warm, cold, sheet, 0)
    constexpr std::size_t MAP_AT = std::size_t(CLIMATE_BANDS) * TABLE_ROWS * 4, MAP_CELLS = 6 * CLIMATE_MAP_N * CLIMATE_MAP_N;
    std::vector<float> table(MAP_AT + MAP_CELLS * 8, 0.0f);   // then the map (shaders/climate_table.glsl)
    ClimateMap heat;
    Pools pools;   // a small sea's lakes; empty: its water is one sea
    double rain_kept = 1;
    double contrast = 1;   // equator to pole, the model's over Earth's

    // 1. The crust.
    auto run_crust = [&](int crust_n, Buffer &h_, Buffer &marks_, Buffer &more_, Buffer &noise_) {
        Rng rng(stream(desc.seed, POLE));
        Vec3 pole = normalized({rng.uniform(-0.3, 0.3), 1.0, rng.uniform(-0.3, 0.3)});
        struct {
            float pole[4];
            float roughness, dichotomy, unused, pad;
        } u = {{float(pole.x), float(pole.y), float(pole.z), 0}, float(d("roughness")), float(d("dichotomy")), 0, 0};
        Kernel::Layout layout;
        layout.read_buffers = 1;
        layout.buffers = 4;
        layout.uniforms = 1;
        Kernel crust(device, "rock_crust", layout);
        Bindings b;
        b.read_buffers = {&lattice};
        b.buffers = {&h_, &marks_, &more_, &noise_};
        b.uniforms = {{&u, sizeof u}};
        crust.run_all_faces(b, crust_n);
    };
    run_crust(n, height, marks, more, noise);

    double pixel = R * PI / 2 / n;
    // Craters are drawn down to about a texel in radius: the real record's
    // small ones (the Moon has ~130k over 5 km) are its texture at any bake
    // size; dust fills the small ones.
    double rmin = std::max(1.2 * pixel, 1.0) * (1 + 1.5 * d("dust"));
    const double age_gyr = d("age_gyr");
    const double surface_gyr = d("surface_age_gyr") >= 0 ? d("surface_age_gyr") : age_gyr;
    st.surface_age_gyr = surface_gyr;
    st.smallest_air_km = smallest_crater_km(d("atmosphere_bar"), d("gravity"));
    CraterInputs cin;
    cin.R = R, cin.rate = d("impact_rate"), cin.density = d("craters"), cin.slope = d("crater_slope");
    cin.largest_km = d("largest_basin"), cin.seed = desc.crater_seed.value_or(desc.seed), cin.smallest_air_km = st.smallest_air_km;
    cin.exposure_gyr = history_on ? age_gyr : surface_gyr;
    cin.system_gyr = age_gyr;
    std::vector<Crater> record = crater_record(cin, rmin, STATS_CRATER_KM / 2, &st.smallest_km);
    st.record_size = int(record.size());
    // The craters the history's grid can hold (four of its texels across)
    // are carved into it and shaped by it, not drawn after.
    std::vector<char> carved_in(record.size(), 0);
    std::vector<char> landed(record.size(), 0);   // drawn by the bake, or carved where its ground was there first
    std::vector<Carve> carves;
    const double crater_Dc = crater_transition_km(d("gravity")), crater_deep = deepest_crater_km(d("gravity"));
    auto depth_of = [&](double radius) {   // the crater kernel's depth law, fresh
        const double D = 2 * radius;
        const double raw = 0.2 * (D > crater_Dc ? crater_Dc * std::pow(D / crater_Dc, 0.3) : D);
        return crater_deep * std::tanh(raw / crater_deep);
    };
    {
        const double hpx = R * PI / 2 / 256;
        if (history_on && desc.test_carves.empty()) {
            for (std::size_t k = 0; k < record.size(); k++)
                if (2 * record[k].radius >= 4 * hpx) {
                    carved_in[k] = 1;
                    carves.push_back({record[k].c, record[k].radius, depth_of(record[k].radius),
                                      HISTORY_SPAN_MYR - record[k].age_myr, record[k].id});
                }
        }
        for (std::size_t k = 0; k < desc.test_carves.size(); k++) {
            const auto &tc = desc.test_carves[k];
            carves.push_back({tc.c, tc.radius_km, depth_of(tc.radius_km), tc.clock_myr, TEST_CARVE | k});
        }
    }

    // 1b. The history: plates raise belts, rivers cut and fill over 200 Myr
    // on a grid of 256 a face (whatever the output), then carried to n.
    std::vector<float> state_map;   // the rock state, as a picture (keep_state)
    // Each texel's surface age (Myr) and, with a history, its height and sea:
    // the craters it can hold, and which lie under water.
    std::vector<float> surface_myr, history_h, lowered, laid;
    RockState ground;   // the history's rock at the end, at n
    std::vector<float> ice_dug;   // how far its ice ages lowered each texel, km (empty: none)
    double history_sea = -1e9;
    std::vector<Fracture> fractures;   // the history's, then a test's
    std::vector<Vent> vents;
    if (history_on) {
        constexpr int HISTORY_N = 256;
        HistoryInput in;
        in.seed = desc.seed;
        in.plates_given = desc.test_plates;
        in.radius_km = R;
        in.gravity = d("gravity");
        in.water_km = climate > 0 ? d("water_km") : 0;
        in.continents = d("continents");
        in.rain_strength = d("erosion") * climate;
        in.hadley_deg = hadley;
        in.erodibility_contrast = d("erodibility_contrast");
        in.noon_rain = noon.rain;
        in.ice = d("ice");
        in.basement = d("basement_plates") > 0.5;   // pass 1: older plates under today's continents
        in.lid = lid;
        in.plumes = d("shields");
        in.rift = d("rift");
        in.contraction_km = d("contraction");
        in.tessera = d("tessera");
        in.basement_continents = d("basement_continents");
        in.old_granite = in.basement_continents > 0 ? smooth01(d("water_km") / GRANITE_WATER_KM) : 0;
        in.heat = d("heat");
        in.history_n = HISTORY_N;
        in.out_n = n;
        in.carves = carves;
        in.crust_formed_myr = HISTORY_SPAN_MYR - 1000 * surface_gyr;
        if (model_on)
            in.land_ice = [&](const std::vector<double> &land) {
                ClimateInput ci = climate_input();
                ci.land = land;
                LandIce ice;
                const ClimateBands today = run_climate(ci), cold = ice_age_climate(ci, today);
                ice.now_km = std::min(land_ice_water_km(today, land, R, d("gravity")), in.water_km);
                ice.cold_km = std::clamp(land_ice_water_km(cold, land, R, d("gravity")), ice.now_km,
                                         std::min(ice.now_km + ICE_AGE_MOST_KM, in.water_km));
                ice.age.line_km.assign(cold.snow_line_km.begin(), cold.snow_line_km.end());
                ice.age.snow_m.assign(cold.snow_m.begin(), cold.snow_m.end());
                ice.age.mean_k.assign(cold.t_mean.begin(), cold.t_mean.end());
                ice.age.lapse_k_km = lapse_k_per_km(d("atmosphere_bar"));
                return ice;
            };
        // The key: everything that shapes the terrain but the climate's rain
        // and belt, which a held sweep freezes on purpose.
        uint64_t key = 1469598103934665603ull;
        auto mix_key = [&](double v) {
            uint64_t b;
            std::memcpy(&b, &v, sizeof b);
            key = (key ^ b) * 1099511628211ull;
        };
        for (double v : {double(in.seed), in.radius_km, in.gravity, in.water_km, in.continents, d("erosion"),
                         in.erodibility_contrast, in.ice, double(d("tidally_locked") > 0.5), double(in.basement), double(in.history_n),
                         double(in.out_n), d("age_gyr"), d("impact_rate"), d("craters"), d("crater_slope"),
                         d("largest_basin"), in.crust_formed_myr, double(in.lid), in.plumes, in.rift,
                         in.contraction_km, in.tessera, in.basement_continents, in.old_granite, in.heat})
            mix_key(v);
        for (const Carve &cv : carves)   // the test's own carves too
            for (double v : {cv.c.x, cv.c.y, cv.c.z, cv.radius_km, cv.clock_myr})
                mix_key(v);
        const bool reuse = held && held->key == key && held->height.size() == texels;
        if (reuse)
            ;   // the shared history stands in for this one
        else if (n == HISTORY_N)
            in.crust_256 = height.read<float>();
        else {
            const std::size_t t256 = std::size_t(6) * HISTORY_N * HISTORY_N;
            Buffer h256(device, t256 * sizeof(float)), m256(device, t256 * 16), o256(device, t256 * 16),
                f256(device, t256 * 16);
            run_crust(HISTORY_N, h256, m256, o256, f256);
            in.crust_256 = h256.read<float>();
        }
        History past = reuse ? *held : run_history(in);
        if (held && !reuse) {
            *held = past;
            held->key = key;
        }
        height.upload(past.height);
        surface_myr = past.state.formed_myr;
        history_h = past.height;
        history_sea = past.sea_km;
        lowered = past.lowered_km;
        laid = past.buried_km;
        ground = past.state;
        ice_dug = past.ice_dug_km;
        st.glacier_share = past.ice_share;
        fractures = past.fractures;
        vents = past.vents;
        // Carves by the crater's id: a held history may come from a record
        // the air or the size drew differently.
        std::unordered_map<uint64_t, std::size_t> by_id;
        for (std::size_t k = 0; k < record.size(); k++)
            by_id[record[k].id] = k;
        for (const Carved &cd : past.carved) {
            auto it = by_id.find(cd.id);
            if (it == by_id.end() || cd.end_relief_km <= 0.25 * cd.fresh_depth_km)
                continue;
            landed[it->second] = 1;   // still a basin: it may hold a lake
            if (2 * record[it->second].radius >= STATS_CRATER_KM)
                st.carved_alive++;
        }
        if (keep_state)
            state_map = state_colours(past.state);
    }
    std::vector<float> more_cpu = more.read<float>();
    fractures.insert(fractures.end(), desc.test_fractures.begin(), desc.test_fractures.end());
    st.vents = int(vents.size());
    {
        uint64_t hsh = 1469598103934665603ull;
        auto mix = [&](double v) {
            uint64_t b;
            std::memcpy(&b, &v, sizeof b);
            hsh = (hsh ^ b) * 1099511628211ull;
        };
        for (const Fracture &fc : fractures) {
            for (double v : {double(fc.kind), fc.width_km, fc.throw_km, fc.age_myr, double(fc.path.size())})
                mix(v);
            for (const Vec3 &p : fc.path)
                for (double v : {p.x, p.y, p.z})
                    mix(v);
        }
        st.fracture_hash = fractures.empty() ? 0 : hsh;
        st.fractures = int(fractures.size());
    }

    // 2-4. Old craters, the lava, young craters: runs of craters between which
    // the flood happens.
    if (surface_myr.empty())
        surface_myr.assign(texels, float(1000 * surface_gyr));
    // The floor of worn-out craters under the record's, on dry ground: dust fills
    // it, and an icy crust's flow takes the most of it.
    if (climate <= 0 && d("craters") > 0) {
        constexpr double WORN_DEPTH = 0.34;   // of a cell's size: the slope of LOLA's highlands
        struct {
            float R, dc, strength, smallest;
            uint32_t seed, pad[3];
        } u = {float(R), float(crater_transition_km(d("gravity"))),
               float(WORN_DEPTH * std::min(d("craters") * std::sqrt(std::min(d("impact_rate"), 1.0)), 1.2) * (1 - 0.7 * d("dust")) * (1 - 0.5 * d("ice"))),
               float(st.smallest_air_km), uint32_t(stream(desc.crater_seed.value_or(desc.seed), WORN_GROUND)), {0, 0, 0}};
        Buffer age(device, texels * sizeof(float));
        age.upload(surface_myr);
        Kernel::Layout layout;
        layout.read_buffers = 1;
        layout.buffers = 1;
        layout.uniforms = 1;
        Kernel worn(device, "rock_worn", layout);
        Bindings b;
        b.read_buffers = {&age};
        b.buffers = {&height};
        b.uniforms = {{&u, sizeof u}};
        worn.run_all_faces(b, n);
    }
    const double exposure_eff = effective_exposure_gyr(cin.exposure_gyr, cin.rate, cin.system_gyr);
    // rock.flood_time: the share of the record landed before the flood.
    bool floods = d("volcanism") > 0 || d("dichotomy") > 0;
    // On an overturned lid the flood is the overturn: as old as the surface.
    const double flood_myr = d("tessera") > 0 ? 0.98 * 1000 * surface_gyr
                                              : sample_age_myr(1 - d("flood_time"), exposure_eff, cin.system_gyr),
                 rays_myr = d("rays") * 4500;
    // How long a crater shows bright: a small one's thin blanket is stirred into the soil sooner. And on young
    // ground the youngest fifth alone, for the rest is hardly older than they are. (The fifth and the 10 km: ours.)
    auto bright_myr = [&](const Crater &cr) { return std::min(rays_myr * std::min(1.0, cr.radius / 10), 0.2 * 1000 * d("age_gyr")); };
    const double degrade = d("degradation");
    // An old sea's salt is laid when it dried, over the ground of that time.
    const bool salted = d("salt") > 0 && climate < 1;
    const double dried_myr = 1000 * d("dried_gyr");
    std::vector<float> bed_km, bed_h;   // that sea's depth, and the ground it lay on
    std::vector<std::vector<int>> runs(1);
    // Events between the runs, oldest first: the flood, and the fractures in
    // batches by age (those older than the flood, those younger), each at its
    // median age -- craters older are drawn before it, younger after.
    constexpr int FLOOD = -1, SEA_DRIES = -2;
    struct Event {
        double age_myr;
        int batch;   // FLOOD, SEA_DRIES, or a batch of fractures
        std::size_t run = std::size_t(-1);
    };
    std::vector<Event> events;
    std::vector<std::vector<Fracture>> batches;
    std::vector<std::vector<std::size_t>> batch_of;   // each batch's fractures, by index
    {
        std::vector<std::size_t> older, younger;
        for (std::size_t f = 0; f < fractures.size(); f++)
            (floods && fractures[f].age_myr >= flood_myr ? older : younger).push_back(f);
        // Each side in up to FRACTURE_BINS batches of about equal count by age
        // (one height readback each), drawn at their median age.
        constexpr std::size_t FRACTURE_BINS = 16;
        for (auto *g : {&older, &younger}) {
            if (g->empty())
                continue;
            std::stable_sort(g->begin(), g->end(), [&](std::size_t a, std::size_t b) {
                return fractures[a].age_myr > fractures[b].age_myr;
            });
            const std::size_t bins = std::min(FRACTURE_BINS, g->size());
            for (std::size_t q = 0; q < bins; q++) {
                const std::size_t lo = q * g->size() / bins, hi = (q + 1) * g->size() / bins;
                std::vector<Fracture> b;
                std::vector<std::size_t> idx(g->begin() + long(lo), g->begin() + long(hi));
                for (std::size_t f : idx)
                    b.push_back(fractures[f]);
                events.push_back({fractures[idx[idx.size() / 2]].age_myr, int(batches.size())});
                batches.push_back(std::move(b));
                batch_of.push_back(std::move(idx));
            }
        }
        if (floods)
            events.push_back({flood_myr, FLOOD});
        if (salted)
            events.push_back({dried_myr, SEA_DRIES});
        std::stable_sort(events.begin(), events.end(),
                         [](const Event &a, const Event &b) { return a.age_myr > b.age_myr; });
    }
    std::size_t next_event = 0;
    std::vector<int> bright;
    double wear_sum[3] = {0, 0, 0}, wear_n[3] = {0, 0, 0}, soft_sum = 0;   // all, hard rock, soft beds
    std::vector<float> buried;  // where the flood or the plain covered the ground
    std::vector<int> counted;   // the record's survivors over STATS_CRATER_KM, kept by their ground
    for (std::size_t k = 0; k < record.size(); k++) {
        Crater &cr = record[k];
        if (carved_in[k])
            continue;   // in the history: its shape is the terrain's now
        const std::size_t t = texel_of(cr.c, n);
        if (cr.age_myr >= surface_myr[t])
            continue;   // older than the ground it would lie on
        // Worn by its place: the bedrock lowering the history measured there
        // and what it laid down (per Myr, extrapolated over the crater's age),
        // against its depth -- the history's erosion already went by the
        // rock's hardness and loose cover; and by gardening, today's
        // degradation by age.
        double soft = 0;
        // Gardening: topographic diffusion by the rain of small impacts
        // (Fassett & Thomson 2014: kappa ~5.5 m2/Myr on the Moon), wearing a
        // crater as kappa t / D2 -- a 1 km crater on old mare is worn, a 20 km
        // one barely; `degradation` over the Moon's scales it.
        constexpr double GARDEN_KM2_MYR = 5.5e-6, GARDEN_FULL = 0.01, DEGRADE_MOON_KNOB = 0.6;
        double worn = degrade / DEGRADE_MOON_KNOB * GARDEN_KM2_MYR * cr.age_myr / (GARDEN_FULL * 4 * cr.radius * cr.radius);
        if (!lowered.empty()) {
            const Rock kind = Rock(ground.rock[t]);
            // Loose cover shapes a crater by its thickness against the crater's
            // size (Quaide & Oberbeck 1968): bedrock rules under a tenth of the
            // diameter, the layer from a quarter.
            // On plate worlds, as before stage 3b: any cover over 2 m (the spec
            // keeps them unchanged; their soils are metres, not breccia).
            const double weathered = lid ? smooth01((ground.regolith_km[t] / (2 * cr.radius) - 0.1) / 0.15)
                                         : smooth01(ground.regolith_km[t] / 0.002);
            worn += (double(lowered[t]) + laid[t]) / HISTORY_SPAN_MYR * cr.age_myr / depth_of(cr.radius);
            soft = std::max(kind == Rock::Sedimentary ? 1.0 : 0.0, weathered);
        }
        cr.wear = 1 - std::exp(-worn);
        cr.soft = soft;
        // An icy crust flows: the big old craters relax (Schenk 2002: Ganymede's
        // and Callisto's craters shallow past ~30-60 km; palimpsests are the
        // largest), faster where warmer; small ones keep their shape.
        cr.relax = d("ice") >= 0.5 ? smooth01(cr.age_myr / 1000) * smooth01((tmean - 70) / 60) *
                                         smooth01((2 * cr.radius - 40) / 80)
                                   : 0;
        if (2 * cr.radius >= STATS_CRATER_KM) {
            wear_sum[0] += cr.wear, wear_n[0]++, soft_sum += cr.soft;
            if (!lowered.empty()) {
                const Rock kind = Rock(ground.rock[t]);
                const int c = kind == Rock::Basement || kind == Rock::Metamorphic ? 1 : kind == Rock::Sedimentary ? 2 : 0;
                if (c)
                    wear_sum[c] += cr.wear, wear_n[c]++;
            }
        }
        if (!history_h.empty() && double(history_h[t]) < history_sea) {
            // Under the sea: its water filters impactors as air does (a column
            // of 10 g bar a km).
            const double depth = history_sea - double(history_h[t]);
            const bool young_big = surface_myr[t] < 200 && 2 * cr.radius >= STATS_CRATER_KM && cr.wear < 0.75;
            st.young_sea_landed += young_big;
            if (cr.luck >= air_survival_share(2 * cr.radius,
                                              smallest_crater_km(d("atmosphere_bar") + 10 * d("gravity") * depth,
                                                                 d("gravity"))))
                continue;
        }
        if (2 * cr.radius >= STATS_CRATER_KM && cr.wear < 0.75)
            counted.push_back(int(k));
        if (cr.radius < st.smallest_km)
            continue;   // in the record, too small to draw
        while (next_event < events.size() && cr.age_myr < events[next_event].age_myr) {
            events[next_event++].run = runs.size();
            runs.emplace_back();
        }
        runs.back().push_back(int(k));
        landed[k] = 1;
        if (cr.age_myr > 2000)
            for (double v : {cr.c.x, cr.c.y, cr.c.z, cr.radius})
                st.drawn_old.push_back(v);
        if (cr.age_myr < bright_myr(cr) && cr.radius < 0.1 * R)
            bright.push_back(int(k));
    }
    for (; next_event < events.size(); next_event++)
        events[next_event].run = runs.size();
    // Craters over a fracture drawn on the wrong side of it in time: a
    // crater younger than the fracture should lie over it (drawn after), an
    // older one be cut by it (drawn before).
    {
        constexpr int COARSE = 64;
        std::vector<std::vector<uint32_t>> at(std::size_t(6) * COARSE * COARSE);
        std::vector<std::size_t> run_of(fractures.size(), 0);
        for (std::size_t b = 0; b < batches.size(); b++)
            for (const Event &e : events)
                if (e.batch == int(b))
                    for (std::size_t f : batch_of[b])
                        run_of[f] = e.run;
        for (std::size_t f = 0; f < fractures.size(); f++)
            for (std::size_t k = 0; k < fractures[f].path.size(); k++) {
                std::vector<uint32_t> &l = at[texel_of(fractures[f].path[k], COARSE)];
                if (l.empty() || l.back() != uint32_t(f))
                    l.push_back(uint32_t(f));
            }
        for (std::size_t r = 0; r < runs.size(); r++)
            for (int k : runs[r]) {
                const Crater &cr = record[std::size_t(k)];
                for (uint32_t f : at[texel_of(cr.c, COARSE)]) {
                    st.fracture_pairs++;
                    if ((r >= run_of[f]) != (cr.age_myr < fractures[f].age_myr))
                        st.fracture_order_violations++;
                }
            }
        // (The history's carves are not counted: each remakes its floor as
        // rock of its own age, which a fracture older than it skips.)
    }
    st.mean_wear = wear_sum[0] / std::max(wear_n[0], 1.0);
    st.soft_mean = soft_sum / std::max(wear_n[0], 1.0);
    st.wear_hard = wear_sum[1] / std::max(wear_n[1], 1.0);
    st.wear_soft = wear_sum[2] / std::max(wear_n[2], 1.0);

    std::vector<float> crater_data(record.size() * 8, 0.0f);
    for (std::size_t k = 0; k < record.size(); k++) {
        const Crater &cr = record[k];
        float *v = &crater_data[k * 8];
        v[0] = float(cr.c.x), v[1] = float(cr.c.y), v[2] = float(cr.c.z), v[3] = float(cr.radius);
        v[4] = float(cr.wear), v[5] = float(cr.soft + (cr.cluster ? 2 : 0)), v[6] = float(cr.relax),
        v[7] = float(std::min(cr.age_myr / 4500, 1.0));
    }
    Buffer crater_buf(device, std::max<std::size_t>(16, crater_data.size() * sizeof(float)));
    if (!crater_data.empty())
        crater_buf.upload(crater_data);
    std::vector<std::vector<uint32_t>> run_order(runs.size()), run_levels(runs.size());
    std::size_t total = 0;
    for (std::size_t r = 0; r < runs.size(); r++) {
        schedule(record, runs[r], R, n, desc.serial, run_order[r], run_levels[r]);
        total += run_order[r].size();
        st.levels += int(run_levels[r].size());
    }
    st.craters = int(total);
    std::vector<uint32_t> order;
    for (const auto &o : run_order)
        order.insert(order.end(), o.begin(), o.end());
    Buffer order_buf(device, std::max<std::size_t>(16, order.size() * sizeof(uint32_t)));
    if (!order.empty())
        order_buf.upload(order);

    Kernel::Layout cl;
    cl.read_buffers = 3;
    cl.buffers = 2;
    cl.uniforms = 1;
    cl.threads_x = int(CRATER_THREADS);
    cl.threads_y = 1;
    Kernel crater_kernel(device, "rock_crater", cl);
    struct {
        uint32_t first, craters;
        float R, Dc, pad0;
        int32_t n;
        float deepest, pad;
    } cu = {0, 0, float(R), float(crater_transition_km(d("gravity"))), 0, n,
            float(deepest_crater_km(d("gravity"))), 0};
    Bindings cb;
    cb.read_buffers = {&crater_buf, &order_buf, &more};
    cb.buffers = {&height, &marks};
    cb.uniforms = {{&cu, sizeof cu}};
    const bool debug = std::getenv("ECUMENE_ROCK_DEBUG") != nullptr;
    auto report = [&](const char *when) {
        if (!debug)
            return;
        std::vector<float> h = height.read<float>();
        auto [lo, hi] = std::minmax_element(h.begin(), h.end());
        std::fprintf(stderr, "rock: %-12s height %.2f to %.2f km\n", when, double(*lo), double(*hi));
    };
    report("crust");
    // Each crater's texels (its boxes), to bound the work in one submission.
    std::vector<double> work(record.size(), 0.0);
    for (uint32_t k : order)
        for (int f = 0; f < 6; f++) {
            std::array<int, 4> b = cap_box(f, record[k].c, CRATER_REACH * record[k].radius / R, n);
            work[k] += double(std::max(0, b[2] - b[0])) * double(std::max(0, b[3] - b[1]));
        }
    double queued = 0;
    uint32_t first = 0;
    for (std::size_t r = 0; r <= runs.size(); r++) {
        if (r > 0)
            report("craters");
        for (const Event &e : events) {
            if (e.run != r)
                continue;
            if (e.batch == SEA_DRIES) {
                bed_h = height.read<float>();
                const int wide = std::max(3, n / 12) | 1;
                bed_km = detail::old_sea_depth(bed_h, box_faces(bed_h, n, wide), solid_angles(n), n,
                                               d("salt") * SALT_SEA_KM);
            } else if (e.batch == FLOOD) {
                std::vector<float> h = height.read<float>(), m = marks.read<float>(), fl = noise.read<float>();
                const std::vector<float> bare = h;
                detail::flood(h, m, more_cpu, fl, n, d("volcanism"), d("dichotomy"), &buried);
                if (history_sea > -1e8)
                    detail::settle_sea_lava(h, bare, solid_angles(n), n, R, history_sea);
                height.upload(h);
                marks.upload(m);
                report("flood");
            } else {
                Fields fl;
                fl.n = n;
                fl.height = height.read<float>();
                draw_fractures(fl, R, batches[std::size_t(e.batch)], surface_myr, degrade);
                height.upload(fl.height);
                report("fractures");
            }
        }
        if (r == runs.size())
            break;
        for (uint32_t count : run_levels[r]) {
            for (uint32_t done = 0; done < count; done += MAX_GROUPS) {
                cu.first = first + done;
                cu.craters = std::min(MAX_GROUPS, count - done);
                crater_kernel.run_items(cb, std::size_t(cu.craters) * CRATER_THREADS);
                for (uint32_t k = cu.first; k < cu.first + cu.craters; k++)
                    queued += work[order[k]];
                if (queued > CRATER_WORK_PER_SUBMIT)
                    device.flush(false), queued = 0;
            }
            first += count;
        }
    }

    // The survivors: those on ground the flood buried after they formed are gone.
    if (buried.empty()) {
        buried.assign(texels, 0.0f);
        for (std::size_t t = 0; t < texels; t++)
            buried[t] = more_cpu[t * 4 + 2];
    }
    {
        double low = 0, all = 0;
        for (int f = 0, t = 0; f < 6; f++)
            for (int j = 0; j < n; j++)
                for (int i = 0; i < n; i++, t++) {
                    const double a = cube_texel_solid_angle(i, j, n);
                    all += a;
                    low += a * (buried[std::size_t(t)] > 0.5f);
                }
        st.lowland_share = low / all;
        // An overturned lid's old ground left standing, and the rest's ages
        // (the flood's where it flooded).
        double old = 0;
        std::vector<float> ages;
        for (int f = 0, t = 0; f < 6; f++)
            for (int j = 0; j < n; j++)
                for (int i = 0; i < n; i++, t++) {
                    const bool flooded = floods && buried[std::size_t(t)] > 0.5f;
                    const double age = flooded ? flood_myr : double(surface_myr[std::size_t(t)]);
                    if (age > 1000)
                        old += cube_texel_solid_angle(i, j, n);
                    else
                        ages.push_back(float(age));
                }
        st.tessera_share = old / all;
        st.plains_age_spread_gyr = (quantile(ages, 0.9) - quantile(ages, 0.1)) / 1000;
    }
    if (floods) {
        st.flooded.assign(texels, 0);
        for (std::size_t t = 0; t < texels; t++)
            st.flooded[t] = buried[t] > 0.99f;
    }
    for (int k : counted) {
        const Crater &cr = record[std::size_t(k)];
        const std::size_t t = texel_of(cr.c, n);
        const bool lowland = buried[t] > 0.5f;
        if (floods && lowland && cr.age_myr >= flood_myr)
            continue;
        st.craters_20km++;
        st.craters_20km_lowland += lowland;
        st.craters_20km_young_sea += !history_h.empty() && surface_myr[t] < 200 && double(history_h[t]) < history_sea;
    }

    // Bright floors and rays.
    st.bright = int(bright.size());
    if (!bright.empty()) {
        std::vector<float> data(bright.size() * 16 * 4, 0.0f);
        for (std::size_t k = 0; k < bright.size(); k++) {
            const Crater &cr = record[std::size_t(bright[k])];
            float *v = &data[k * 64];
            double a = cr.radius / R, reach = (cr.radius > 8 ? 11 : 2.5) * a;
            v[0] = float(cr.c.x), v[1] = float(cr.c.y), v[2] = float(cr.c.z), v[3] = float(cr.radius);
            v[4] = float(1 - cr.age_myr / std::max(bright_myr(cr), 1e-6) * 0.95);
            v[5] = float(a);
            v[6] = float(std::cos(std::min(reach, PI)));
            Rng rng(stream(desc.crater_seed.value_or(desc.seed), RAY_STREAM, cr.id));
            for (int w = 0; w < RAY_WAVES; w++) {
                float *x = &v[8 + 4 * w];
                x[0] = float(3 + long(rng.uniform() * 38));   // randint(3, 40)
                x[1] = float(rng.uniform(0, 6.28));
                x[2] = float(rng.uniform(0.4, 1));
            }
        }
        Buffer bright_buf(device, data.size() * sizeof(float));
        bright_buf.upload(data);
        Kernel::Layout bl;
        bl.read_buffers = 2;
        bl.buffers = 1;
        bl.uniforms = 1;
        Kernel bk(device, "rock_bright", bl);
        struct {
            uint32_t count, pad[3];
        } bu = {uint32_t(bright.size()), {0, 0, 0}};
        Bindings b;
        b.read_buffers = {&bright_buf, &more};
        b.buffers = {&marks};
        b.uniforms = {{&bu, sizeof bu}};
        bk.run_all_faces(b, n);
    }

    // 5. Valleys, calderas and lineae, on the CPU. The volcanoes are the
    // history's (lid worlds' plumes), their tops for the cloud plumes.
    std::vector<Vent> paterae;
    std::vector<Top> tops;
    for (const Vent &v : vents)
        tops.push_back({v.c, v.radius_rad});
    if (d("valleys") > 0 || d("paterae") > 0 || d("lineae") > 0) {
        Fields fl;
        fl.n = n;
        fl.height = height.read<float>();
        fl.marks = marks.read<float>();
        fl.more = more.read<float>();
        auto random = [&](Stream s_) {
            auto rng = std::make_shared<Rng>(stream(desc.seed, s_));
            return StampRandom{[rng] { return rng->uniform(); }, [rng] { return rng->normal(); }};
        };
        StampRandom r_valleys = random(VALLEYS), r_calderas = random(CALDERAS), r_lineae = random(LINEAE);
        valleys(fl, d("valleys"), r_valleys);
        paterae = calderas(fl, int(d("paterae")), r_calderas);
        lineae(fl, d("radius_km"), int(d("lineae")), r_lineae);
        height.upload(fl.height);
        marks.upload(fl.marks);
        more.upload(fl.more);
        report("late history");
    }

    // 6. A nitrogen-ice sheet: one body of ice, filled as water fills a basin
    // (a priority flood from the lowest point of the broad height, always
    // taking the lowest neighbour next) until it covers its share.
    if (d("nitrogen") > 0) {
        std::vector<float> h = height.read<float>(), fl = noise.read<float>();
        std::vector<float> broad = box_faces(box_faces(h, n, std::max(3, n / 12) | 1), n, std::max(3, n / 12) | 1);
        std::vector<uint8_t> in(texels, 0), queued(texels, 0);
        using Entry = std::pair<float, uint32_t>;
        std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> front;
        uint32_t start = uint32_t(std::min_element(broad.begin(), broad.end()) - broad.begin());
        front.push({broad[start], start});
        queued[start] = 1;
        const std::size_t want = std::size_t(d("nitrogen") * double(texels));
        std::size_t filled = 0;
        std::vector<float> under;
        while (!front.empty() && filled < want) {
            uint32_t t = front.top().second;
            front.pop();
            in[t] = 1;
            under.push_back(h[t]);
            ++filled;
            int f = int(t / uint32_t(n * n)), j = int(t / uint32_t(n)) % n, i = int(t % uint32_t(n));
            const int di[4] = {1, -1, 0, 0}, dj[4] = {0, 0, 1, -1};
            for (int k = 0; k < 4; k++) {
                int a = i + di[k], b = j + dj[k];
                std::size_t u;
                if (a >= 0 && a < n && b >= 0 && b < n)
                    u = (std::size_t(f) * std::size_t(n) + std::size_t(b)) * std::size_t(n) + std::size_t(a);
                else   // past the edge: on through the next face
                    u = texel_of(cube_texel_direction(f, a, b, n), n);
                if (!queued[u]) {
                    queued[u] = 1;
                    front.push({broad[u], uint32_t(u)});
                }
            }
        }
        std::vector<float> mask(texels);
        for (std::size_t t = 0; t < texels; t++)
            mask[t] = in[t];
        mask = box_faces(mask, n, std::max(3, n / 128) | 1);   // a soft shore
        for (std::size_t t = 0; t < texels; t++)
            fl[t * 4 + 2] = float(smooth01(mask[t] * 2 - 0.5));
        noise.upload(fl);
        struct {
            float level, cells, relief, pad;
        } u = {float(quantile(under, 0.5)), float(R / d("cell_km")), 0.12f, 0};
        Kernel::Layout layout;
        layout.buffers = 3;
        layout.read_buffers = 1;
        layout.uniforms = 1;
        Kernel ice(device, "rock_ice", layout);
        Bindings b;
        b.read_buffers = {&more};
        b.buffers = {&height, &marks, &noise};
        b.uniforms = {{&u, sizeof u}};
        ice.run_all_faces(b, n);
        report("nitrogen");
    }

    // 7. Water and climate: the sea fills the lows to hold `water_km` over the
    // whole world; the air is wetter near it (flood.x, for the surface). The
    // climate's weight grows with the water, so dry worlds are unchanged.
    // Seas boil away as the world warms past ~340 K (mean): the climate's
    // weight falls with them, gone by ~380 K.
    double sea = -1e9;
    // Recent lava: the volcanoes' flows younger than FLOWS_SHOW_MYR, as many as
    // the world's heat now makes; weather and dust fade them (rock_surface.comp).
    std::vector<float> fresh_lava, lava_tone;
    double fresh_mean = 0;
    const bool sulfurous = d("sulfur") >= 0.5 && !paterae.empty();   // its flows come from its paterae, and its frosts and fallout soon cover them
    if (sulfurous || (!vents.empty() && d("sulfur") < 0.5 && d("ice") < 0.5)) {
        const double world = R / 3390, warm = d("heat");
        const double rate = FLOWS_PER_MYR * warm * warm * warm * world * world;
        // Past FLOWS_MAX the older ones lie buried under the rest.
        const double span = sulfurous ? 1 : std::min({FLOWS_SHOW_MYR, 1000 * age_gyr, FLOWS_MAX / std::max(rate, 1e-6)});
        const int count = sulfurous ? int(0.8 * double(paterae.size())) : int(std::lround(rate * span));
        // Run on a grid of 512 a face whatever the bake's size (a flow field
        // is tens of km wide), over its broad ground; its edges roughened after.
        constexpr int FLOWS_N = 512;
        const std::vector<float> h = box_faces(height.read<float>(), n, std::max(1, n / 64) | 1), fl = noise.read<float>();
        std::vector<float> ground_h, rough;
        for (int f = 0; f < 6; f++)
            for (int j = 0; j < FLOWS_N; j++)
                for (int i = 0; i < FLOWS_N; i++) {
                    const std::size_t t = texel_of(cube_texel_direction(f, i, j, FLOWS_N), n);
                    ground_h.push_back(h[t]);
                    rough.push_back(0.03f * fl[t * 4] + 0.04f * fl[t * 4 + 1]);
                }
        // Volcanoes, a few of them far busier than the rest, and fissures
        // through the lid: one for every few flows.
        auto rng = std::make_shared<Rng>(stream(desc.seed, LAVA_FLOWS));
        StampRandom random{[rng] { return rng->uniform(); }, [rng] { return rng->normal(); }};
        std::vector<Vent> sources = sulfurous ? paterae : vents;
        for (Vent &v : sources)
            v.activity *= std::exp(1.2 * rng->normal());
        const std::vector<Vent> fissures = fissure_vents(ground_h, FLOWS_N, sources, sulfurous ? 0 : count / 6,
                                                         smooth01((warm - 1) / 2), random);
        sources.insert(sources.end(), fissures.begin(), fissures.end());
        const std::vector<float> age = lava_flows(ground_h, rough, FLOWS_N, R, sources, count, span,
                                                  sulfurous ? IO_FLOW_KM2 : FLOW_KM2 * std::max(warm, 1.0), random);
        const double fade = sulfurous ? IO_FADE_MYR : 1 / (1 / FLOWS_FADE_MYR + d("dust") / FLOWS_DUST_MYR);   // both wear it away
        fresh_lava.assign(texels, 0.0f);
        lava_tone.assign(texels, 0.0f);
        // The flows this many Myr back are drawn; older ones lie between them, of every age, not all as old as
        // the crust. At the rate the drawn ones came, ground waits `wait` for its next flow.
        double met = 0;
        for (const float a : age)
            met += a < NO_FLOW ? 1.0 / double(age.size()) : 0;
        const double wait = span / -std::log(1 - std::clamp(met, 1e-4, 0.999));
        double fresh_sum = 0;
        double covered = 0, sphere = 0;
        for (int f = 0, t = 0; f < 6; f++)
            for (int j = 0; j < n; j++)
                for (int i = 0; i < n; i++, t++) {
                    const Vec3 c = cube_texel_direction(f, i, j, n);
                    const double jx = fl[std::size_t(t) * 4 + 1], jy = fl[(std::size_t(t) * 4 + 5) % (texels * 4)], w = 1.5 / FLOWS_N;
                    const FlowPart p = flow_part(age, FLOWS_N, normalized({c.x + w * jx, c.y + w * jy, c.z - w * jx}), R, PI / 2 * R / n);
                    // Ground no flow reached is lava too on a young lid, as old as its crust.
                    // Each flow's own make and crust (ropy, blocky, glassy): a tone, by its age's digits.
                    auto look = [&](float a) -> std::pair<double, double> {
                        if (a < NO_FLOW)
                            return {std::exp(-double(a) / fade), std::fmod(double(a) * 7919.0, 1.0)};
                        if (lid && !sulfurous)
                            {
                            const double old = std::min(double(surface_myr[std::size_t(t)]), 1000 * surface_gyr);
                            const double since = span - wait * std::log(std::clamp(0.5 + 0.5 * std::tanh(1.5 * fl[std::size_t(t) * 4]), 0.02, 1.0));
                            return {std::exp(-std::min(old, since) / fade), std::clamp(0.6 + 0.25 * fl[std::size_t(t) * 4], 0.0, 1.0)};
                        }
                        return {0.0, -1.0};
                    };
                    const auto top = look(p.age), under = look(p.others);
                    const double part = p.covered;
                    fresh_lava[std::size_t(t)] = float(part * top.first + (1 - part) * under.first);
                    lava_tone[std::size_t(t)] = float(std::clamp(top.second < 0 ? 0.0 : under.second < 0 ? top.second : part * top.second + (1 - part) * under.second, 0.0, 1.0));
                    const double solid = cube_texel_solid_angle(i, j, n);
                    sphere += solid, covered += solid * (p.age >= NO_FLOW ? 0 : p.others < NO_FLOW ? 1 : part), fresh_sum += solid * fresh_lava[std::size_t(t)];
                }
        st.flow_share = covered / sphere;
        st.flow_fresh = fresh_sum / sphere;
        fresh_mean = sulfurous ? 0 : st.flow_fresh;
        report("lava flows");
    }
    // Each climate band's water balance: rain against open water's
    // evaporation, 1 where the rain wins (crater lakes stand there).
    std::vector<char> band_wet;
    bool rivers_on = false;
    if (!bed_km.empty()) {
        // What still shows of the salt: none where the ground was dug, buried
        // or remade since (a crust is metres thick), and of the rest what dust
        // has not covered -- the thickest, where the last brine pooled, longest.
        const std::vector<float> h = height.read<float>(), fl = noise.read<float>();
        const std::vector<double> area = solid_angles(n);
        std::vector<std::pair<float, uint32_t>> thick;
        double bed = 0, kept = 0, sphere = 0;
        for (std::size_t t = 0; t < texels; t++) {
            sphere += area[t];
            bed_km[t] *= float(1 - smooth01(std::abs(double(h[t]) - bed_h[t]) / SALT_BURIED_KM));
            if (surface_myr[t] < dried_myr)
                bed_km[t] = 0;
            if (bed_km[t] > 0) {
                bed += area[t];
                thick.push_back({float(bed_km[t] * std::exp(0.6 * fl[t * 4] + 0.5 * fl[t * 4 + 1])), uint32_t(t)});
            }
        }
        std::sort(thick.begin(), thick.end(), std::greater<>());
        const double shown = bed * std::exp(-d("dried_gyr") / SALT_COVERED_GYR);
        float least = 0;   // the thinnest that shows
        for (const auto &[score, t] : thick) {
            if (kept >= shown) {
                bed_km[t] = 0;
            } else {
                kept += area[t];
                least = score;
            }
        }
        // Dust laps over its edges: near the least it shows through only in part.
        if (kept < bed)
            for (const auto &[score, t] : thick)
                bed_km[t] *= float(smooth01((double(score) / std::max(double(least), 1e-9) - 1) / 0.8));
        st.salt_share = kept / sphere;
        for (std::size_t k = 0; k < record.size(); k++)
            if (landed[k] && !carved_in[k] && record[k].age_myr < dried_myr) {
                st.later_craters++;
                st.later_salted += bed_km[texel_of(record[k].c, n)] > 0;
            }
    }
    if (climate > 0) {
        std::vector<float> h = height.read<float>();
        std::vector<double> area(texels);
        double sphere = 0;
        for (int f = 0, t = 0; f < 6; f++)
            for (int j = 0; j < n; j++)
                for (int i = 0; i < n; i++, t++)
                    sphere += area[std::size_t(t)] = cube_texel_solid_angle(i, j, n);
        sea = detail::level_holding(h, area, d("water_km"));   // the level that holds the water
        // Rock standing alone in the sea is cut down by waves, at the ice ages'
        // low seas ~0.13 km down, in far less time than most has stood, and has
        // sunk since, as guyots have. That is a crater's rim that landed after
        // the history (its own coasts it wore itself), and where no plates
        // rebuild them, any islet whose surroundings are deep but a volcano.
        if (!history_h.empty()) {
            constexpr double WAVE_BASE_KM = 0.25, DEEP_KM = 0.2, ISLET_KM = 250;
            const double cut = sea - WAVE_BASE_KM;
            const std::vector<float> round = box_faces(h, n, std::max(3, int(std::lround(2 * ISLET_KM / R * n / (PI / 2)))) | 1);
            bool planed = false;
            for (int f = 0, t = 0; f < 6; f++)
                for (int j = 0; j < n; j++)
                    for (int i = 0; i < n; i++, t++) {
                        const std::size_t k = std::size_t(t);
                        if (h[k] <= cut)
                            continue;
                        double w = history_h[k] < sea - 0.02 && h[k] > history_h[k] ? 1 : 0;
                        double base = w > 0 ? std::max(cut, double(history_h[k])) : cut;
                        double alone = lid ? smooth01((cut - round[k]) / DEEP_KM) : 0;
                        if (alone > 0) {
                            const Vec3 c = cube_texel_direction(f, i, j, n);
                            for (const Vent &v : vents)
                                alone = std::min(alone, smooth01(angle_between(c, v.c) / std::max(v.radius_rad, 1e-3) - 1));
                        }
                        if (alone > w)
                            w = alone, base = cut;
                        else if (alone > 0)
                            base += alone * (cut - base);
                        if (w > 0)
                            h[k] = float(h[k] + climate * w * (base - h[k])), planed = true;
                    }
            if (planed)
                height.upload(h);
        }
        std::vector<float> band_sun;   // each band's sunlight, over the mean
        double gyre = 0;   // the gyres' strength (rock_moisture.comp): the model's alone
        if (model_on) {
            // The climate and the coasts make each other: ice on land draws the
            // sea down, and land where sea was is brighter and grows more ice
            // (grow_ice). The bands find where that ends, being quick; the map,
            // whose summers are better, goes on from there. Two amounts of ice
            // are the same where the coasts they leave are.
            const double water = d("water_km"), g_m_s2 = d("gravity");
            std::vector<int> band(texels);
            for (int f = 0, t = 0; f < 6; f++)
                for (int j = 0; j < n; j++)
                    for (int i = 0; i < n; i++, t++)
                        band[std::size_t(t)] = climate_band(cube_texel_direction(f, i, j, n).y);
            ClimateInput ci = climate_input();
            struct Coasts {
                double sea = 0, share = 0;   // the sea's level, and how much of the world it covers
                std::vector<double> land;
            };
            std::map<double, Coasts> tried;
            auto coasts = [&](double ice) -> const Coasts & {
                auto [it, fresh] = tried.try_emplace(ice);
                Coasts &c = it->second;
                if (fresh) {
                    c.sea = ice > 0 ? detail::level_holding(h, area, water - ice) : sea;
                    c.land = land_by_band(h, area, band, c.sea);
                    double all = 0;
                    for (int b = 0; b < CLIMATE_BANDS; b++) {
                        const double w = std::cos(band_lat_deg(b) * PI / 180);
                        c.share += w * (1 - c.land[std::size_t(b)]), all += w;
                    }
                    c.share /= all;
                }
                return c;
            };
            auto same = [&](double a, double b) { return std::abs(coasts(a).share - coasts(b).share) < SAME_COASTS; };
            auto by_bands = [&](double ice) {
                ci.land = coasts(ice).land;
                return run_climate(ci);
            };
            const GrownIce guess = grow_ice(water, 0, [&](double ice) {
                const ClimateBands c = by_bands(ice);
                return IceWanted{land_ice_water_km(c, ci.land, R, g_m_s2), c.snowball};
            }, same);
            struct Settled {
                double ice = 0, wants = 0;
                ClimateBands bands;
                ClimateMap map;
            } at;
            const GrownIce ice = grow_ice(water, guess.locked_km, [&](double l) {
                ClimateBands c = by_bands(l);
                const std::vector<float> land = map_land(h, n, coasts(l).sea);
                ClimateMap m = run_climate_map(ci, c, land, CLIMATE_MAP_N, R);
                const double mean_k = m.global_mean_k;
                const IceWanted w{std::min(land_ice_water_km(with_map_snow(c, m, land), ci.land, R, g_m_s2), water), sea_frozen(m, land)};
                if (!w.frozen || l <= 0)
                    at = {l, w.km, std::move(c), std::move(m)};
                if (std::getenv("ECUMENE_ROCK_DEBUG"))
                    std::fprintf(stderr, "rock: with %.3f km of water in land ice, %.1f K%s, and ice for %.3f km\n", l, mean_k, w.frozen ? ", frozen over" : "", w.km);
                return w;
            }, same);
            double locked = ice.locked_km;
            // Where they are the same, what the map wants is the better figure.
            if (!ice.frozen && at.wants != locked && same(locked, at.wants)) {
                ClimateBands c = by_bands(at.wants);
                if (!c.snowball)
                    locked = at.wants, at.bands = std::move(c);
            }
            if (ice.frozen) {
                // A snowball's sea ice still turns to vapour, and over ages feeds
                // sheets that drew Earth's sea down hundreds of metres: as far as
                // they want, while there is sea enough to feed them. Both models
                // begin frozen: the bands may have said thawed, but only just, and
                // the map may be on its way.
                locked = std::min(at.wants, water);
                if (coasts(locked).share < SNOWY_SEA) {
                    double lo = 0, hi = locked;
                    for (int k = 0; k < 8; k++) {
                        const double mid = 0.5 * (lo + hi);
                        (coasts(mid).share < SNOWY_SEA ? hi : lo) = mid;
                    }
                    locked = lo;
                }
                ci.from_ice = true;
                at.bands = by_bands(locked);
                at.map = run_climate_map(ci, at.bands, map_land(h, n, coasts(locked).sea), CLIMATE_MAP_N, R);
            }
            sea = coasts(locked).sea, ci.land = coasts(locked).land;
            ClimateBands model = std::move(at.bands);
            heat = std::move(at.map);
            st.climate_mean_k = heat.global_mean_k, st.climate_bands_k = model.global_mean_k;
            if (!std::isfinite(heat.global_mean_k) || !std::isfinite(model.global_mean_k))
                throw std::runtime_error("the climate did not settle: its temperatures are not numbers");
            // The gyres run on the equator-to-pole contrast (Earth's ~57 K).
            double eq = 0, eqw = 0, po = 0, pow_ = 0;
            for (int b = 0; b < CLIMATE_BANDS; b++) {
                const double lat = std::abs(band_lat_deg(b)), c = std::cos(lat * PI / 180);
                if (lat < 10)
                    eq += c * model.t_mean[std::size_t(b)], eqw += c;
                if (lat > 80)
                    po += c * model.t_mean[std::size_t(b)], pow_ += c;
            }
            gyre = std::clamp((eq / eqw - po / pow_) / 57.0, 0.0, 1.5);
            contrast = std::clamp((eq / eqw - po / pow_) / 57.0, 0.3, 2.0);
            st.land_ice_km = locked;
            band_sun = model.sunlight;
            // Rain's unit is the equator's ~2 m a year; open water evaporates
            // ~0.9 m a year at Earth's mean (lakes: ~0.6 m cool, ~2 m hot),
            // rising with heat as the model's demand does.
            band_wet.assign(std::size_t(CLIMATE_BANDS), 0);
            for (int b = 0; b < CLIMATE_BANDS; b++)
                band_wet[std::size_t(b)] = 2000.0 * model.rain[std::size_t(b)] > 900.0 * model.demand[std::size_t(b)];
            for (int b = 0; b < CLIMATE_BANDS; b++) {
                float *row = &table[std::size_t(b) * TABLE_ROWS * 4];
                for (int s = 0; s < CLIMATE_STEPS; s++)
                    row[s * 4] = model.t_k[std::size_t(b) * CLIMATE_STEPS + std::size_t(s)];
                float *mean = row + CLIMATE_STEPS * 4, *range = mean + 4;
                mean[0] = model.t_mean[std::size_t(b)];
                mean[1] = model.ice[std::size_t(b)];
                mean[2] = model.rain[std::size_t(b)];
                mean[3] = 0;
                range[0] = model.t_warm[std::size_t(b)];
                range[1] = model.t_cold[std::size_t(b)];
                range[2] = model.snow_net[std::size_t(b)] > 0 ? 1.0f : 0.0f;
            }
        }
        if (model_on && d("water_km") > 0 && !band_wet.empty()) {
            // Too little water to join up lies in lakes, each as large as the
            // rain about it feeds; and air so short of it rains less. What dries
            // them is sunlight as well as warmth: under thick air a pole is as
            // warm as the equator, and half as sunny.
            constexpr double HOLLOWS_KM = 0.3;   // where ground of organics dissolves: as deep as Titan's seas (ours)
            double under = 0;
            for (std::size_t t = 0; t < texels; t++)
                under += h[t] < sea ? area[t] : 0;
            if (under < POOLS_UNDER * sphere) {
                std::vector<float> falls(texels), dries(texels);
                for (int f = 0, t = 0; f < 6; f++)
                    for (int j = 0; j < n; j++)
                        for (int i = 0; i < n; i++, t++) {
                            const double x = std::clamp((std::asin(std::clamp(cube_texel_direction(f, i, j, n).y, -1.0, 1.0)) * 180 / PI + 90) / 180 * CLIMATE_BANDS - 0.5, 0.0, CLIMATE_BANDS - 1.001);
                            const std::size_t b = std::size_t(x);
                            const float *row = &table[(b * TABLE_ROWS + CLIMATE_STEPS) * 4], *next = row + TABLE_ROWS * 4;
                            falls[std::size_t(t)] = float(2000 * (row[2] + (next[2] - row[2]) * (x - double(b))));
                            dries[std::size_t(t)] = float(900 * evaporative_demand(row[0] + (next[0] - row[0]) * (x - double(b))) * (band_sun[b] + (band_sun[b + 1] - band_sun[b]) * (x - double(b))));
                        }
                pools = dissolve_hollows(make_grid(n, R), h, falls, dries, std::max(d("water_km") - st.land_ice_km, 0.0), HOLLOWS_KM * d("organics") * d("methane"),
                                         desc.seed);
                height.upload(h);
                sea = *std::min_element(h.begin(), h.end()) - 1e-3;
                for (int b = 0; b < CLIMATE_BANDS; b++)
                    table[(std::size_t(b) * TABLE_ROWS + CLIMATE_STEPS) * 4 + 2] *= float(std::min(pools.wetness, 1.0) / std::max(double(band_sun[std::size_t(b)]), 0.1));   // the surface weighs it against warmth alone
                st.pool_share = pools.share;
                double far = 0;
                for (int f = 0, t = 0; f < 6; f++)
                    for (int j = 0; j < n; j++)
                        for (int i = 0; i < n; i++, t++)
                            far += pools.level_km[std::size_t(t)] != NO_POOL && std::abs(cube_texel_direction(f, i, j, n).y) > 0.766 ? area[std::size_t(t)] : 0;
                st.pool_polar = pools.share > 0 ? far / sphere / pools.share : 0;
                if (std::getenv("ECUMENE_ROCK_DEBUG"))
                    std::fprintf(stderr, "rock: lakes over %.4f of the world, %.0f%% of them past 50 degrees; the air %.3f as wet as a sea world's\n", pools.share, 100 * st.pool_polar, pools.wetness);
            }
        }
        if (std::getenv("ECUMENE_ROCK_DEBUG")) {
            std::vector<float> sorted = h;
            std::sort(sorted.begin(), sorted.end());
            std::fprintf(stderr, "rock: height percentiles");
            for (int p : {5, 20, 30, 50, 70, 80, 95})
                std::fprintf(stderr, " %d%%=%.2f", p, sorted[sorted.size() * std::size_t(p) / 100]);
            std::fprintf(stderr, " km\n");
            // The coasts' ground, as shares of the world (Earth: ~0.05 a shelf within
            // 130 m under the sea, ~0.05 a plain within 130 m over it).
            double shelf = 0, plain = 0, under = 0, all = 0;
            for (std::size_t t = 0; t < texels; t++) {
                const double z = double(h[t]) - sea;
                all += area[t];
                under += z < 0 ? area[t] : 0;
                shelf += z < 0 && z > -0.13 ? area[t] : 0;
                plain += z >= 0 && z < 0.13 ? area[t] : 0;
            }
            std::fprintf(stderr, "rock: sea %.3f km over %.3f, shelf %.4f, plain %.4f, land ice %.4f km, mean %.2f K\n", sea,
                         under / all, shelf / all, plain / all, st.land_ice_km, st.climate_mean_k);
        }
        std::vector<float> ocean(texels);
        for (std::size_t t = 0; t < texels; t++)
            ocean[t] = h[t] < sea ? 1.0f : 0.0f;
        struct {
            float sea, hadley, gyre, locked;
        } u = {float(sea), float(hadley), float(gyre), float(noon.n)};
        Kernel::Layout layout;
        layout.read_buffers = 4;
        layout.buffers = 2;
        layout.uniforms = 1;
        Buffer near_sea(device, texels * sizeof(float)), basins(device, texels * sizeof(float));
        near_sea.upload(detail::moisture_sea(h, n, sea, detail::MOISTURE_STEP_RAD));
        basins.upload(detail::moisture_sea(h, n, sea, detail::BASIN_LAND_RAD));
        std::vector<float> winds(noon.n ? noon.aloft : std::vector<float>(4, 0.0f));
        for (std::size_t t = 0; t < noon.rain.size(); t++)
            winds[t * 4 + 3] = noon.rain[t];
        Buffer steady(device, winds.size() * sizeof(float));
        steady.upload(winds);
        Kernel moisture(device, "rock_moisture", layout);
        Bindings b;
        b.read_buffers = {&height, &near_sea, &basins, &steady};
        b.buffers = {&noise, &climate_buf};
        b.uniforms = {{&u, sizeof u}};
        moisture.run_all_faces(b, n);
        st.sea_level_km = sea;
        if (model_on) {   // the surface squares the year's rain (rock_surface.comp): what keeps its total
            const std::vector<float> moist = noise.read<float>(), local = climate_buf.read<float>();
            double once = 0, twice = 0;
            std::size_t t = 0;
            for (int f = 0; f < 6; f++)
                for (int j = 0; j < n; j++)
                    for (int i = 0; i < n; i++, t++) {
                        const auto band = std::size_t(climate_band(cube_texel_direction(f, i, j, n).y));
                        const double r = table[(band * TABLE_ROWS + CLIMATE_STEPS) * 4 + 2] * (0.5 + 0.5 * moist[t * 4]) * local[t * 4 + 1] + local[t * 4 + 2];
                        once += area[t] * r, twice += area[t] * r * r;
                    }
            rain_kept = twice > 0 ? once / twice : 1;
        }

        // Rivers, on the final height: the history cut their valleys; this
        // finds where they run now, past the craters and the stamps.
        if (history_on && d("erosion") > 0) {
            std::vector<float> fl = noise.read<float>();
            const Grid g = make_grid(n, R);
            const std::vector<float> river =
                rivers(g, h, rain_field(g, d("erosion") * climate, hadley, noon.rain), sea,
                       desc.seed + 1);
            for (std::size_t t = 0; t < texels; t++)
                fl[t * 4 + 1] = river[t];
            noise.upload(fl);
            rivers_on = true;
            st.river_max = *std::max_element(river.begin(), river.end());
            report("rivers");
        }
        double wet = 0;
        for (std::size_t t = 0; t < texels; t++)
            wet += area[t] * ocean[t];
        st.ocean_share = wet / sphere;
    }

    // body.season 0 is the height of the northern summer: the model's warmest
    // step at 45 N (with the sea's lag), and the year on from it.
    double season_step = -1;
    if (model_on && d("season") >= 0) {
        int warm = 0;
        const std::size_t b45 = std::size_t((45.0 + 90) / 180 * CLIMATE_BANDS);
        for (int s = 1; s < CLIMATE_STEPS; s++)
            if (table[(b45 * TABLE_ROWS + std::size_t(s)) * 4] > table[(b45 * TABLE_ROWS + std::size_t(warm)) * 4])
                warm = s;
        season_step = std::fmod(warm + std::fmod(d("season"), 1.0) * CLIMATE_STEPS, double(CLIMATE_STEPS));
    }
    for (std::size_t c = 0; c < heat.t_mean.size(); c++) {
        float *cell = &table[MAP_AT + c * 4];
        cell[0] = heat.t_mean[c];
        cell[1] = season_step < 0 ? heat.t_mean[c] : heat.t_k[c * CLIMATE_STEPS + std::size_t(season_step) % CLIMATE_STEPS];
        cell[2] = heat.t_warm[c];
        cell[3] = heat.snow_net[c] > 0 ? 1.0f : 0.0f;
        cell[MAP_CELLS * 4] = heat.sea_ice[c];
        cell[MAP_CELLS * 4 + 1] = float(heat.ice_edge);
    }
    // The tilt and the season (body.obliquity_deg, body.season).
    const Seasons sky = seasons(d("obliquity_deg"), d("season"), hadley);

    // The maps.
    // Colder with height, 6.5 K a km under air like Earth's (none airless),
    // about the world's mean surface (the sea's surface over the sea), so
    // the mean temperature stays tmean however much water there is.
    const double lapse = d("lapse") >= 0 ? d("lapse") : lapse_k_per_km(d("atmosphere_bar"));
    double surface_km = 0;
    std::vector<float> lakes;   // each texel's crater lake surface, km (NO_LAKE: none)
    {
        std::vector<float> h = height.read<float>();
        double sum = 0, solid = 0;
        for (int f = 0, t = 0; f < 6; f++)
            for (int j = 0; j < n; j++)
                for (int i = 0; i < n; i++, t++) {
                    const double a = cube_texel_solid_angle(i, j, n);
                    sum += a * std::max(double(h[std::size_t(t)]), sea);
                    solid += a;
                }
        surface_km = sum / solid;

        // Crater lakes, on a world with water and a climate: in the craters
        // that landed (drawn or carved) wide enough to hold one, in bands
        // where rain beats evaporation.
        lakes.assign(texels, NO_LAKE);
        if (!pools.level_km.empty()) {   // all of them, already
            lakes = pools.level_km;
        } else if (!band_wet.empty() && d("water_km") > 0) {
            auto band_of = [&](const Vec3 &v) {
                const double lat = std::asin(std::clamp(v.y, -1.0, 1.0)) * 180 / PI;
                return std::size_t(std::clamp(int((lat + 90) / 180 * CLIMATE_BANDS), 0, CLIMATE_BANDS - 1));
            };
            const double texel_km = R * PI / 2 / n;
            std::vector<const Crater *> basins;
            for (std::size_t k = 0; k < record.size(); k++)
                if (landed[k] && record[k].radius >= 1.5 * texel_km && band_wet[band_of(record[k].c)])
                    basins.push_back(&record[k]);
            lakes = crater_lakes(h, n, R, basins, sea, &st.lakes);
            double under = 0;
            for (int f = 0, t = 0; f < 6; f++)
                for (int j = 0; j < n; j++)
                    for (int i = 0; i < n; i++, t++)
                        if (lakes[std::size_t(t)] != NO_LAKE) {
                            under += cube_texel_solid_angle(i, j, n);
                            st.lake_texels++;
                            st.lake_dry_texels += !band_wet[band_of(cube_texel_direction(f, i, j, n))];
                        }
            st.lake_share = under / solid;
            // The hollows ice dug fill to their spill, where it is wet enough.
            if (!ice_dug.empty()) {
                constexpr double SHALLOWEST_KM = 0.01;
                const Routing r = route(make_grid(n, R), h, std::vector<float>(texels, 1.0f), sea);
                std::map<double, std::pair<double, double>> basins_dug;   // by its level: its texels, and those ice dug
                for (std::size_t t = 0; t < texels; t++)
                    if (h[t] > sea && r.lake_level[t] > double(h[t])) {
                        auto &b = basins_dug[r.lake_level[t]];
                        b.first += 1, b.second += ice_dug[t] > 0;
                    }
                double all = 0, cold = 0;
                for (int f = 0, t = 0; f < 6; f++)
                    for (int j = 0; j < n; j++)
                        for (int i = 0; i < n; i++, t++) {
                            const std::size_t k = std::size_t(t);
                            if (h[k] <= sea || lakes[k] != NO_LAKE || r.lake_level[k] <= double(h[k]) + SHALLOWEST_KM)
                                continue;
                            const auto &b = basins_dug[r.lake_level[k]];
                            const Vec3 v = cube_texel_direction(f, i, j, n);
                            if (b.second < 0.5 * b.first || !band_wet[band_of(v)])
                                continue;
                            lakes[k] = float(r.lake_level[k]);
                            const double a = cube_texel_solid_angle(i, j, n);
                            all += a, cold += std::abs(v.y) > 0.643 ? a : 0;
                        }
                st.ice_lake_share = all / solid, st.ice_lake_cold = all > 0 ? cold / all : 0;
                if (std::getenv("ECUMENE_ROCK_DEBUG"))
                    std::fprintf(stderr, "rock: lakes the ice dug over %.4f of the world, %.0f%% of them past 40 degrees\n", st.ice_lake_share, 100 * st.ice_lake_cold);
            }
        }
    }
    // Sand on the wind (src/rock/sand.*), over the ground as it now lies.
    std::vector<float> sand_table;   // four a cell of SAND_N, after the climate's own: its cover, how swept the rest is, how dark it is
    if (d("wind_ms") > 0 && d("air_kg_m3") > 0) {
        constexpr int M = SAND_N;
        // How much a world wears to sand, m over its open ground (ours): with
        // water at work, about what Earth's deserts hold (a fifth of them under some 25 m); without, what its
        // winds have ground, as its dust.
        constexpr double WET_M = 5, DRY_M = 0.2, WET_MYR = 1, DRY_MYR = 20;
        // Haze's fallout, clumped to sand, falls everywhere: Titan's dunes hold 206,000 to 427,000 km3 of it.
        // No ice age has come and gone to stir it: it has lain since its haze began, or a good part of that.
        constexpr double HAZE_M = 3.5, HAZE_MYR = 100;
        const double fallen = d("organics") * (climate > 0 ? 1 : 0);
        const std::size_t cells = std::size_t(6) * M * M;
        const bool locked = d("tidally_locked") > 0.5, icy = d("organics") > 0.5 || d("ice") > 0.5 || d("methane") > 0.5;
        const std::vector<float> h = height.read<float>(), moist = noise.read<float>(), local = climate_buf.read<float>();
        const std::vector<float> t_map = heat.t_mean;
        SandInput in;
        in.radius_km = R, in.gravity = d("gravity"), in.air_kg_m3 = d("air_kg_m3"), in.wind_ms = d("wind_ms");
        in.grain_kg_m3 = icy ? 1000 : 2650;   // ice and organics, or rock
        in.hadley_deg = hadley, in.contrast = contrast, in.obliquity_deg = d("obliquity_deg"), in.locked = locked;
        in.fallout = fallen > 0.5;
        in.myr = in.fallout ? HAZE_MYR : climate > 0 ? WET_MYR : DRY_MYR;
        in.height_km.assign(cells, 0.0f), in.made_m = in.loose = in.dark = in.sea = in.height_km;
        const bool kinds = ground.rock.size() == texels;
        auto wetness = [&](std::size_t t, const Vec3 &v, double t_k) {   // as rock_surface.comp's climate_colour, less its noise
            double rain;
            if (locked) {
                rain = local[t * 4 + 3];
            } else {
                rain = table[(std::size_t(climate_band(v.y)) * TABLE_ROWS + CLIMATE_STEPS) * 4 + 2];
            }
            double falls = rain * (0.5 + 0.5 * moist[t * 4]) * local[t * 4 + 1] + local[t * 4 + 2], demand = 1;
            if (model_on)
                falls *= falls * rain_kept;
            if (model_on || locked)
                demand = std::max((1 + std::exp(-0.66)) / (1 + std::exp(-0.06 * (t_k - 288))), 0.05);
            return falls / demand + 0.3 * (rivers_on ? moist[t * 4 + 1] : 0.0f);
        };
        std::size_t c = 0;
        for (int f = 0; f < 6; f++)
            for (int y = 0; y < M; y++)
                for (int x = 0; x < M; x++, c++) {
                    const int x0 = x * n / M, y0 = y * n / M, x1 = std::max((x + 1) * n / M, x0 + 1), y1 = std::max((y + 1) * n / M, y0 + 1);
                    double up = 0, made = 0, loose = 0, dark = 0, under = 0;
                    for (int j = y0; j < y1; j++)
                        for (int i = x0; i < x1; i++) {
                            const std::size_t t = (std::size_t(f) * n + j) * n + i;
                            const Vec3 v = cube_texel_direction(f, i, j, n);
                            const Rock r = kinds ? Rock(ground.rock[t]) : Rock::Basalt;
                            const double z = std::max(double(h[t]), climate > 0 ? sea : -1e30);
                            up += z;
                            dark += r == Rock::Basalt ? 1 : r == Rock::Arc ? 0.6 : r == Rock::Sedimentary ? 0.1 : 0;
                            if (climate > 0 && (h[t] < sea || (!pools.level_km.empty() && pools.level_km[t] != NO_POOL))) {
                                under += 1;
                                continue;
                            }
                            double open = 1;
                            if (climate > 0) {
                                double t_k;
                                if (model_on) {
                                    const std::size_t m = (std::size_t(f) * CLIMATE_MAP_N + j * CLIMATE_MAP_N / n) * CLIMATE_MAP_N + i * CLIMATE_MAP_N / n;
                                    t_k = t_map[m] - lapse * (z - surface_km);
                                    if (heat.snow_net[m] > 0)
                                        open *= 1 - smooth01((272 - t_k) / 6);
                                } else {
                                    t_k = locked_k(tmean, d("atmosphere_bar"), v.x) - lapse * (z - surface_km);
                                }
                                const double wet = wetness(t, v, t_k);
                                open *= 1 - (model_on ? std::clamp((wet - 0.05) / 0.275, 0.0, 1.0) : smooth01(wet * 2.6 - 0.25));
                                open *= 1 - smooth01((273 - t_k) / 8);   // ground frozen for good, then snow
                                open = 1 - climate * (1 - open);
                            }
                            if (d("caps") > 0) {   // polar_limit and polar_into (rock_polar.glsl), less their raggedness
                                const double from_eq = std::asin(std::clamp(locked ? -v.x : v.y, -1.0, 1.0)) * 180 / PI;
                                const double into = locked ? from_eq - d("caps") : std::abs(from_eq) - d("caps") - (from_eq > 0 ? 0 : 3);
                                open *= 1 - smooth01(into / 3 + 0.5);
                            }
                            const double river = rivers_on ? moist[t * 4 + 1] : 0;
                            loose += open;
                            made += open * (climate * WET_M * (0.8 + (r == Rock::Sedimentary ? 0.6 : 0) + 2 * river) + (1 - climate) * DRY_M * d("dust")) * (1 - fallen) + HAZE_M * fallen;
                        }
                    const double all = double(x1 - x0) * (y1 - y0);
                    in.height_km[c] = float(up / all), in.made_m[c] = float(made / all), in.loose[c] = float(loose / all);
                    in.dark[c] = float(dark / all * (1 - 0.95 * smooth01(climate / 0.3)) * (1 - fallen) + fallen), in.sea[c] = float(under / all);
                }
        // (Where there is water, basalt's grains rot to clay and quartz outlives them:
        // Earth's black dunes lie by young lava alone. How much is left is ours.)
        const SandMap map = run_sand(in);
        sand_table.assign(cells * 4, 0.0f);
        double under = 0, open = 0, deep = 0, polar = 0, tropic = 0;
        c = 0;
        for (int f = 0; f < 6; f++)
            for (int y = 0; y < M; y++)
                for (int x = 0; x < M; x++, c++) {
                    const double a = cube_texel_solid_angle(x, y, M) / (4 * PI);
                    sand_table[c * 4] = map.cover[c], sand_table[c * 4 + 1] = map.swept[c], sand_table[c * 4 + 2] = map.dark[c];
                    under += a * map.cover[c], open += a * in.loose[c], deep += a * map.sand_m[c];
                    polar += std::abs(cube_texel_direction(f, x, y, M).y) > 0.866 ? a * map.cover[c] : 0;
                    tropic += std::abs(cube_texel_direction(f, x, y, M).y) < 0.5 ? a * map.cover[c] : 0;
                }
        st.sand_share = under, st.sand_dry_share = open > 0 ? under / open : 0, st.sand_m = deep, st.sand_polar = under > 0 ? polar / under : 0, st.sand_tropic = under > 0 ? tropic / under : 0;
        if (std::getenv("ECUMENE_ROCK_DEBUG"))
            std::fprintf(stderr, "rock: sand made %.0f km3, drowned %.0f, lying %.0f, flux %.1f m2/yr\nrock: sand over %.4f of the world, %.3f of its open ground (%.3f); %.0f%% of it past 60 degrees; %.2f m; wind %.1f m/s, air %.3g kg/m3\n",
                         map.made_km3, map.drowned_km3, map.lying_km3, map.flux_m2_yr, under, st.sand_dry_share, open, 100 * st.sand_polar, deep, in.wind_ms, in.air_kg_m3);
        report("sand");
    }
    // A dry world's polar ice, over the ground it buries.
    double sheet = sheet_thickness_km(1, d("gravity"));
    if (d("tidally_locked") > 0.5 && d("caps") > 0) {
        // A night side's worth of ice is spread thin: no thicker than the
        // world's frost (its water, and at least Mars's ~20 m) can make it.
        const double cover = 0.5 * (1 - std::sin(d("caps") * PI / 180)), reach = R * (90 - d("caps")) * PI / 180;
        sheet = std::min(sheet, std::max(d("water_km"), 0.02) / cover / (0.7 * std::sqrt(reach)));
    }
    // The spin turns the wind that drains off it, as Mars's: ~20 degrees at its day.
    const double polar_turn = std::atan(std::tan(20 * PI / 180) * 24.6 / std::max(std::abs(d("rotation_h")), 1.0));
    if (d("caps") > 0) {
        Buffer before(device, texels * sizeof(float));
        before.upload(height.read<float>());
        struct {
            float R, caps, sheet, turn, locked, pad[3];
        } u = {float(R), float(d("caps")), float(sheet), float(polar_turn), float(d("tidally_locked") > 0.5 ? 1 : 0), {}};
        Kernel::Layout layout;
        layout.read_buffers = 2;
        layout.buffers = 1;
        layout.uniforms = 1;
        Kernel polar(device, "rock_polar", layout);
        Bindings b;
        b.read_buffers = {&lattice, &before};
        b.buffers = {&height};
        b.uniforms = {{&u, sizeof u}};
        polar.run_all_faces(b, n);
        report("polar ice");
    }
    // A frozen sea's cracks, on a sheet of their own: the ground beneath and the land are not theirs.
    constexpr double CRACKED_AS_KM = 2000;
    const bool pack = climate > 0 && d("ice_cracks") > 0 && d("lineae") <= 0;
    if (pack) {
        Fields sheet_ice;
        sheet_ice.n = n;
        sheet_ice.height.assign(texels, 0.0f);
        sheet_ice.marks.assign(texels * 4, 0.0f);
        sheet_ice.more.assign(texels * 4, 0.0f);
        auto rng = std::make_shared<Rng>(stream(desc.seed, SEA_ICE));
        StampRandom draw{[rng] { return rng->uniform(); }, [rng] { return rng->normal(); }};
        // As long against the world as Europa's are, and so wider: belts of broken ice, frozen again (ours).
        lineae(sheet_ice, R / std::max(1.0, R / CRACKED_AS_KM), int(d("ice_cracks")), draw);
        std::vector<float> m = more.read<float>();
        for (std::size_t t = 0; t < texels; t++)
            m[t * 4 + 1] = sheet_ice.more[t * 4 + 1], m[t * 4 + 2] = sheet_ice.height[t];
        more.upload(m);
        report("sea ice");
    }
    const double ground_mean = d("albedo") * (1 - 0.5 * fresh_mean * (1 - climate) * (1 - 0.5 * d("dust")));   // fresh basalt ~0.05
    bool painted = false;   // every material at its own albedo already
    Cube albedo(device, n, Format::RGBA32F), normal(device, n, Format::RGBA32F), hcube(device, n, Format::RGBA32F),
        orm(device, n, Format::RGBA32F), emission(device, n, Format::RGBA32F), detail(device, n, Format::RGBA32F),
        detail2(device, n, Format::RGBA32F), coat(device, n, Format::RGBA32F);
    {
        struct {
            float R, iron, mare_dark, ice;
            float dust, rust, sulfur, lineae;
            float chaos, caps, tholins, rivers;
            float sea, climate, tmean, hadley;
            float heat_on, crust, lapse, surface_km;
            float tilt, season_on, season, belt_shift;
            float tidal_lock, star_temp_k, salt, wave_rad;
            float model, season_step, daily_swing, life_k;
            float boil_k, ground_only, ice_tone, sheet;
            float polar_turn, life, ground, soil_tone;
            float air_bar, star_disc, organics, methane;
            float space, ammonia, rain_kept, sand;
            float metal, film, sea_rough, crust_relief;
            float pack, pad[3];
        } u = {float(R), float(d("iron")), float(d("mare_dark")), float(d("ice")), float(d("dust")), float(d("rust")),
               float(d("sulfur")), float(d("lineae")), float(d("chaos")), float(d("caps")), float(d("tholins")),
               float(rivers_on ? 1 : 0),
               float(sea), float(climate), float(tmean), float(hadley), 1, float(LAVA_CRUST_ALBEDO), float(lapse), float(surface_km),
               float(sky.tilt), float(sky.on), float(sky.season), float(sky.shift),
               float(d("tidally_locked") > 0.5 ? 1.0 : 0.0), float(d("star_temp_k")), float(d("salt") * (1 - climate)),
               float(wave_reach(R, d("rotation_h"))),
               float(model_on ? 1 : 0), float(season_step),
               float(d("daily_swing_k")), float(model_on ? st.climate_mean_k : 288.0),
               float(d("boiling_k")), 0, float(ICE_LOOK_ALBEDO / 0.95), float(sheet), float(polar_turn), float(d("life")), 1,
               float(std::clamp(d("albedo") / SOIL_ROCK_ALBEDO, 0.6, 1.5)), float(d("atmosphere_bar")),
               float(std::clamp(0.00465 * std::sqrt(d("insolation")) * std::pow(5772 / d("star_temp_k"), 2), 0.001, 0.5)), float(d("organics")), float(d("methane")),
               float((1 - smooth01(d("atmosphere_bar") / 1e-3)) * std::clamp(std::sqrt(d("insolation")), 0.5, 3.0)), float(d("ammonia")), float(rain_kept), float(sand_table.empty() ? 0 : 1),
               float(d("metal")), float(d("film")), float(sea_roughness(d("wind_ms"))), float(std::clamp(9.8 / d("gravity"), 0.3, 4.0)), float(pack ? 1 : 0), {}};
        Kernel::Layout layout;
        layout.read_buffers = 8;
        layout.written = 8;
        layout.uniforms = 1;
        Kernel surface(device, "rock_surface", layout);
        std::vector<float> tables = table;
        tables.insert(tables.end(), sand_table.begin(), sand_table.end());
        Buffer climate_table(device, tables.size() * sizeof(float));
        climate_table.upload(tables);
        std::vector<float> beds(texels * 4, 0.0f);   // a crater lake's surface; an old sea's depth where its salt shows; fresh lava
        for (std::size_t t = 0; t < texels; t++) {
            beds[t * 4] = lakes[t];
            if (!bed_km.empty())
                beds[t * 4 + 1] = bed_km[t];
            if (!fresh_lava.empty())
                beds[t * 4 + 2] = fresh_lava[t], beds[t * 4 + 3] = lava_tone[t];
        }
        // The bare rock's kind, where the history ran: how dark and basaltic, how
        // much laid down in water, softened over a texel or two. Packed beside
        // the lava's tone (a compute stage reads 8 buffers at most); the top
        // byte says whether it is there, holds how far it is a folded belt in its
        // low half, and keeps the bits an ordinary number.
        std::vector<float> dark(texels, 0.0f), laid_down(texels, 0.0f), folded(texels, 0.0f);   // folded: a mountain belt's
        const bool kinds = ground.rock.size() == texels;
        if (kinds) {
            for (std::size_t t = 0; t < texels; t++) {
                const Rock r = Rock(ground.rock[t]);
                dark[t] = r == Rock::Basalt ? 1.0f : r == Rock::Arc ? 0.6f : 0.0f;
                laid_down[t] = r == Rock::Sedimentary ? 1.0f : 0.0f;
                folded[t] = r == Rock::Metamorphic ? 1.0f : 0.0f;
            }
            const Grid kg = make_grid(n, R);
            for (int pass = 0; pass < 2; pass++)
                for (std::vector<float> *v : {&dark, &laid_down, &folded}) {
                    const std::vector<float> was = *v;
                    for (std::size_t t = 0; t < texels; t++) {
                        uint32_t nb[8];
                        const int m = neighbours(kg, uint32_t(t), nb);
                        float sum = 2 * was[t];
                        for (int k = 0; k < m; k++)
                            sum += was[nb[k]];
                        (*v)[t] = sum / float(m + 2);
                    }
                }
        }
        for (std::size_t t = 0; t < texels; t++) {
            auto byte = [](float v) { return uint32_t(std::lround(std::clamp(v, 0.0f, 1.0f) * 255)); };
            const uint32_t bits = byte(beds[t * 4 + 3]) | byte(dark[t]) << 8 | byte(laid_down[t]) << 16 |
                                  (kinds ? 0x30u | uint32_t(std::lround(std::clamp(folded[t], 0.0f, 1.0f) * 15)) : 0x20u) << 24;
            std::memcpy(&beds[t * 4 + 3], &bits, 4);
        }
        Buffer lake_buf(device, beds.size() * sizeof(float));
        lake_buf.upload(beds);
        Bindings b;
        b.read_buffers = {&lattice, &height, &marks, &more, &noise, &climate_buf, &climate_table, &lake_buf};
        b.written = {&albedo, &normal, &hcube, &orm, &emission, &detail, &detail2, &coat};
        b.uniforms = {{&u, sizeof u}};
        // Crust on a melt has a relief of its own, laid on last: nothing older shows through it.
        if (tmean > HEAT_FROM_K) {
            u.ground_only = 2;
            surface.run_faces(b);
            u.ground_only = 0;
            const std::vector<float> raised = hcube.read();
            std::vector<float> h(texels);
            for (std::size_t t = 0; t < texels; t++)
                h[t] = raised[t * 4];
            height.upload(h);
        }
        // rock.albedo is the mean of the dry ground alone; ice, seas, soil,
        // plants and lava keep their own albedos over it, so no material's
        // brightness hangs on how much there is of the others. (A plain dry
        // world is all ground: one pass, scaled at the end.)
        if (climate > 0 || d("caps") > 0 || tmean > HEAT_FROM_K || d("metal") > 0) {
            u.ground_only = 1;
            surface.run_faces(b);
            u.ground = float(ground_mean / std::max(mean_luminance(albedo.read(), n), 1e-9));
            u.ground_only = 0;
            painted = true;
        }
        surface.run_faces(b);
    }
    BakedWorld out;
    out.size = n;
    out.albedo = albedo.read();
    out.state = std::move(state_map);
    out.normal = normal.read();
    out.height = hcube.read();
    out.orm = orm.read();
    out.emission = emission.read();
    out.detail = detail.read();
    out.detail2 = detail2.read();
    out.coat = coat.read();
    bool glossy = false;
    for (std::size_t t = 0; t < out.coat.size() && !glossy; t += 4)
        glossy = out.coat[t] > 0.01f || out.coat[t + 2] > 0.01f;
    if (!glossy)
        out.coat.clear();   // dry ground: no map of nothing
    if (model_on) {
        // The climate's shares, from the detail masks: ice over the world;
        // desert (soil) and plants (grass and forest) over the land.
        double w_all = 0, ice = 0, land = 0, soil = 0, plants = 0;
        for (int f = 0, t = 0; f < 6; f++)
            for (int j = 0; j < n; j++)
                for (int i = 0; i < n; i++, t++) {
                    const double w = cube_texel_solid_angle(i, j, n);
                    const float *m1 = &out.detail[std::size_t(t) * 4], *m2 = &out.detail2[std::size_t(t) * 4];
                    w_all += w;
                    ice += w * m1[2];
                    const double l = m1[0] + m1[1] + m1[2] + m1[3] + m2[0];
                    if (out.height[std::size_t(t) * 4] > float(sea * 1000.0) + 0.5f) {   // land: above the water (the sea, and lakes, stand at their level)
                        land += w * l;
                        soil += w * m1[1];
                        plants += w * (m1[3] + m2[0]);
                    }
                }
        st.ice_share = ice / w_all;
        st.desert_share = land > 0 ? soil / land : 0;
        st.plant_share = land > 0 ? plants / land : 0;
    }

    // Clouds and dust storms.
    if (d("clouds") > 0 || d("dust_storms") > 0) {
        struct {
            float clouds, caps;
            int32_t tops, storms;
            float top[8][4];
            float storm[4][4];
            float sea, climate, hadley, shift;
            float monsoon, tidal_lock;
            int32_t cyclones;
            float eddy;
            float cyclone[4][4];   // xyz center, w signed angular radius (+N CCW, -S CW)
            float eye[4];          // each cyclone's eye radius, radians
            float comma[4][4];     // an extratropical storm: centre, signed angular radius (+ north)
            int32_t commas;
            float model, rust;
            int32_t air_n;
            float rain;
            int32_t wind_n;
            float pad[2];
        } u = {};
        double rain = 0, area = 0;   // the model's, over the whole world
        for (int k = 0; k < CLIMATE_BANDS; k++) {
            const double w = std::cos(((k + 0.5) / CLIMATE_BANDS - 0.5) * PI);
            rain += w * table[(std::size_t(k) * TABLE_ROWS + CLIMATE_STEPS) * 4 + 2], area += w;
        }
        u.rain = float(rain / area);
        u.eddy = float(d("eddy"));
        u.rust = float(d("rust"));
        u.model = float(model_on ? 1 : 0);
        u.sea = float(sea), u.climate = float(climate), u.hadley = float(hadley), u.shift = float(sky.shift);
        u.monsoon = float(sky.on * std::clamp(sky.season, -1.0, 1.0));
        u.tidal_lock = float(d("tidally_locked") > 0.5 ? 1.0 : 0.0);
        u.clouds = float(d("clouds"));
        u.caps = float(d("caps"));
        u.tops = int32_t(std::min<std::size_t>(tops.size(), 8));
        for (int k = 0; k < u.tops; k++) {
            const Top &tp = tops[std::size_t(k)];
            u.top[k][0] = float(tp.c.x), u.top[k][1] = float(tp.c.y), u.top[k][2] = float(tp.c.z), u.top[k][3] = float(tp.a);
        }
        Rng rng(stream(desc.weather_seed.value_or(desc.seed), CLOUDS));
        u.storms = std::min(4, int(d("dust_storms")));
        for (int k = 0; k < u.storms; k++) {
            double x = rng.normal(), y = rng.normal() * 0.5, z = rng.normal();
            if (d("tidally_locked") > 0.5)
                x = std::abs(x);   // raised where the sun heats the ground
            Vec3 c = normalized({x, y, z});
            u.storm[k][0] = float(c.x), u.storm[k][1] = float(c.y), u.storm[k][2] = float(c.z);
            u.storm[k][3] = float(rng.uniform(0.25, 0.6));
        }
        if (model_on && climate > 0.3 && d("clouds") > 0.15) {
            // Tropical cyclones (Gray 1968; Emanuel 1986): over sea warmer than
            // 26.5 C in its warm season, 5 to 20 degrees from the equator,
            // more with more warm sea; cloud 300 to 600 km in radius, eyes 15 to 30 km.
            const float water = float(sea * 1000.0) + 0.5f;   // the sea stands at its level, give or take its rounding
            const auto warm_sea = [&](const Vec3 &dir, std::size_t t) {
                const double lat = std::asin(std::clamp(dir.y, -1.0, 1.0)) * 180 / PI;
                const auto b = std::size_t(std::clamp(int((lat + 90) / 180 * CLIMATE_BANDS), 0, CLIMATE_BANDS - 1));
                return std::abs(lat) >= 5 && std::abs(lat) <= 20 && out.height[t * 4] <= water &&
                       table[(b * TABLE_ROWS + CLIMATE_STEPS + 1) * 4] > 299.65f;
            };
            double warm_km2 = 0;
            for (int f = 0, t = 0; f < 6; f++)
                for (int j = 0; j < n; j++)
                    for (int i = 0; i < n; i++, t++)
                        if (warm_sea(cube_texel_direction(f, i, j, n), std::size_t(t)))
                            warm_km2 += cube_texel_solid_angle(i, j, n) * R * R;
            const auto texel = [&](const Vec3 &dir) {
                const FacePoint p = cube_face_point(dir);
                const auto at = [&](double x) { return std::size_t(std::clamp(int((x * 0.5 + 0.5) * n), 0, n - 1)); };
                return (std::size_t(p.face) * std::size_t(n) + at(p.b)) * std::size_t(n) + at(p.a);
            };
            const auto open_sea = [&](const Vec3 &c) {   // and 200 km about: no storm is born in a bay or a lake
                const double level = std::hypot(c.x, c.z);
                const Vec3 east{c.z / level, 0, -c.x / level};
                const Vec3 north{c.y * east.z - c.z * east.y, c.z * east.x - c.x * east.z, c.x * east.y - c.y * east.x};
                for (int k = 0; k < 8; k++) {
                    const double x = 200 / R * std::cos(k * PI / 4), y = 200 / R * std::sin(k * PI / 4);
                    if (out.height[texel({c.x + x * east.x + y * north.x, c.y + x * east.y + y * north.y, c.z + x * east.z + y * north.z}) * 4] > water)
                        return false;
                }
                return true;
            };
            // One to 5e7 km2: Earth has some 85 a year, a week each, so one or two at a time, over about 7e7.
            // Places drawn on the globe, not from the map's texels, and as many draws for one
            // refused as for one kept: so the storms are the same at every size of map.
            Rng born(stream(desc.weather_seed.value_or(desc.seed), CYCLONES));
            const int want = warm_km2 > 0 ? std::clamp(int(std::lround(warm_km2 / 5e7)), 1, 4) : 0;
            const double low = std::sin(5 * PI / 180), high = std::sin(20 * PI / 180);
            for (int tries = 0; tries < 2000 && u.cyclones < want; tries++) {
                const double lon = born.uniform(0.0, 2 * PI), up = born.uniform(-1.0, 1.0);
                const double radius_km = born.uniform(300, 600), eye_km = born.uniform(15, 30);
                const double y = (up < 0 ? -1 : 1) * (low + (high - low) * std::abs(up)), across = std::sqrt(1 - y * y);
                const Vec3 c{across * std::cos(lon), y, across * std::sin(lon)};
                if (!warm_sea(c, texel(c)) || !open_sea(c))
                    continue;
                bool far = true;
                for (int j = 0; j < u.cyclones; j++)
                    far = far && angle_between(c, Vec3{u.cyclone[j][0], u.cyclone[j][1], u.cyclone[j][2]}) > 2500 / R;
                if (!far)
                    continue;
                const int idx = u.cyclones++;
                u.cyclone[idx][0] = float(c.x), u.cyclone[idx][1] = float(c.y), u.cyclone[idx][2] = float(c.z);
                u.cyclone[idx][3] = float((c.y >= 0 ? 1 : -1) * radius_km / R);
                u.eye[idx] = float(eye_km / R);
                st.cyclone_lat.push_back(std::asin(std::clamp(c.y, -1.0, 1.0)) * 180 / PI);
                st.cyclone_at.push_back(c), st.cyclone_radius.push_back(radius_km / R);
                st.cyclone_eye_km = std::max(st.cyclone_eye_km, eye_km);
            }
            st.cyclones = u.cyclones;
            // Extratropical storms: comma clouds in the storm tracks (~1.6 times
            // the Hadley edge), 800 to 1200 km, either hemisphere.
            const double track = 1.6 * hadley;
            if (track < 75) {
                u.commas = 2 + int(rng.uniform(0.0, 2.999));
                for (int k = 0; k < u.commas; k++) {
                    const double hemi = (k & 1) == 0 ? 1.0 : -1.0;
                    const double lat = hemi * (track + rng.uniform(-5.0, 5.0)) * PI / 180, lon = rng.uniform(0.0, 2 * PI);
                    const Vec3 c{std::cos(lat) * std::cos(lon), std::sin(lat), std::cos(lat) * std::sin(lon)};
                    u.comma[k][0] = float(c.x), u.comma[k][1] = float(c.y), u.comma[k][2] = float(c.z);
                    u.comma[k][3] = float(hemi * rng.uniform(800, 1200) / R);
                }
            }
        }
        Weather air;
        const bool locked = d("tidally_locked") > 0.5;
        if (locked)   // its warmth as the ground has it, for what its air can hold
            for (int f = 0, t = 0; f < 6; f++)
                for (int j = 0; j < CLIMATE_MAP_N; j++)
                    for (int i = 0; i < CLIMATE_MAP_N; i++, t++) {
                        const Vec3 v = cube_texel_direction(f, i, j, CLIMATE_MAP_N);
                        const double k = locked_k(tmean, d("atmosphere_bar"), v.x) +
                                         locked_spun_k(tmean, d("atmosphere_bar"), wave_reach(R, d("rotation_h")), std::asin(std::clamp(v.y, -1.0, 1.0)) * 180 / PI, std::atan2(-v.z, v.x) * 180 / PI);
                        table[MAP_AT + std::size_t(t) * 4] = table[MAP_AT + std::size_t(t) * 4 + 1] = float(k);
                    }
        Buffer cloud_table(device, table.size() * sizeof(float));
        cloud_table.upload(table);
        if (climate > 0 && d("clouds") > 0) {
            WeatherInput wi;
            wi.locked = locked, wi.insolation = d("insolation"), wi.bar = d("atmosphere_bar");
            wi.seed = stream(desc.weather_seed.value_or(desc.seed), WEATHER);
            wi.n = n, wi.radius_km = R, wi.rotation_h = d("rotation_h");
            wi.hadley_deg = hadley, wi.shift_deg = sky.shift, wi.monsoon = u.monsoon, wi.season_step = season_step;
            if (!sky.on && !locked) {
                // The ground shows the year's mean, but weather is one moment's:
                // the seed says when, and the rain belt has followed the sun there.
                Rng when(stream(desc.weather_seed.value_or(desc.seed), WEATHER) + 1);
                wi.shift_deg = seasons(d("obliquity_deg"), when.uniform(), hadley).shift;
                u.shift = float(wi.shift_deg);
            }
            wi.eddy = d("eddy"), wi.contrast = contrast, wi.sea_km = sea;
            wi.height = &height, wi.flood = &noise, wi.climate = &climate_buf, wi.table = &cloud_table;
            for (int k = 0; k < u.cyclones; k++)
                wi.cyclones.push_back({{u.cyclone[k][0], u.cyclone[k][1], u.cyclone[k][2]}, u.cyclone[k][3]});
            air = run_weather(device, wi);
            u.air_n = air.n, u.wind_n = air.wind_n, u.commas = 0;   // the flow makes its own fronts
            st.wind_ms = air.wind_ms, st.eddy_ms = air.eddy_ms;
            report("weather");
        } else {
            air.cloud.assign(2, 0.0f), air.towers.assign(2, 0.0f), air.whole_wind.assign(4, 0.0f);
        }
        Buffer air_buf(device, air.cloud.size() * sizeof(float));
        air_buf.upload(air.cloud);
        Buffer tower_buf(device, air.towers.size() * sizeof(float));
        tower_buf.upload(air.towers);
        Buffer wind_buf(device, air.whole_wind.size() * sizeof(float));
        wind_buf.upload(air.whole_wind);
        Cube clouds(device, n, Format::RGBA32F);
        Kernel::Layout layout;
        layout.read_buffers = 8;
        layout.written = 1;
        layout.uniforms = 1;
        Kernel kernel(device, "rock_clouds", layout);
        Bindings b;
        // The clouds' own noise is the weather's, not the ground's: another weather seed moves all of them.
        Buffer cloud_lattice(device, std::size_t(LATTICE) * LATTICE * LATTICE * sizeof(float));
        cloud_lattice.upload(make_lattice(desc.weather_seed.value_or(desc.seed)));
        b.read_buffers = {&cloud_lattice, &height, &noise, &climate_buf, &cloud_table, &air_buf, &tower_buf, &wind_buf};
        b.written = {&clouds};
        b.uniforms = {{&u, sizeof u}};
        kernel.run_faces(b);
        out.clouds = clouds.read();
    }

    // Occlusion: darker where the surroundings stand higher (World.write's shade).
    std::vector<float> h(texels);
    out.height_min_m = 1e30, out.height_max_m = -1e30;
    double mean = 0;
    for (std::size_t t = 0; t < texels; t++) {
        h[t] = out.height[t * 4] / 1000.0f;
        mean += h[t];
        out.height_min_m = std::min(out.height_min_m, double(out.height[t * 4]));
        out.height_max_m = std::max(out.height_max_m, double(out.height[t * 4]));
    }
    mean /= double(texels);
    double var = 0;
    for (float x : h)
        var += (x - mean) * (x - mean);
    double sd = std::sqrt(var / double(texels));
    std::vector<float> wide = box_faces(h, n, std::max(3, int(std::lround(9.0 * n / 1024))) | 1);
    for (std::size_t t = 0; t < texels; t++)
        out.orm[t * 4] = float(1.0 - 0.55 * std::clamp((wide[t] - h[t]) / (2.0 * sd + 1e-6), 0.0, 1.0));

    // A plain dry world's albedo to its mean, normals at true scale, the occlusion's
    // strength: the giants' finish (flow::apply_look).
    flow::GiantLook look;
    look.bond = painted ? mean_luminance(out.albedo, n) : ground_mean;
    look.contrast_floor = 0;
    look.occlusion = 0.6;
    flow::apply_look(out, look);

    char note[120];
    std::snprintf(note, sizeof note, "%d craters in %d passes, %d bright", st.craters, st.levels, st.bright);
    out.note = note;
    if (stats)
        *stats = st;
    return out;
}

}   // namespace ecumene::rock
