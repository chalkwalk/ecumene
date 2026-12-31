#include "core/bake.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cmath>
#include <cstdio>
#include <stdexcept>

#include "core/air.hpp"
#include "core/cube.hpp"
#include "core/derive.hpp"
#include "core/conditions.hpp"
#include "core/star.hpp"
#include "core/glow.hpp"
#include "flow/giant.hpp"
#include "flow/spectrum.hpp"
#include "flow/look.hpp"
#include "flow/sim.hpp"
#include "rock/rocky.hpp"

namespace ecumene {

namespace {

// The grey of the empty world: the mean albedo of a dusty rock, linear.
constexpr float EMPTY_GREY = 0.25f;

// How fluid_advect's tools/planet.sh runs a generated planet: 500 000
// particles at 512 texels a face (kept in proportion at other sizes), 4000
// steps, the surface rebuilt every 500 so respawned particles sample it.
constexpr int GIANT_PARTICLES_AT_512 = 500000;
constexpr int GIANT_WARMUP = 4000;

// The air over a rocky surface (docs/unified_space.md, surface visibility).
constexpr double DECK_SKIPPED_ABOVE = 0.99;    // surface visibility above which no deck is baked
constexpr double VEIL_SKIPPED_ABOVE = 0.999;   // and above which nothing is veiled at all
// A plain veil (no `giant.*` deck): its mean albedo and its colour, from
// clear gas (Rayleigh blue-white, 0.6) to haze (tholin orange, which absorbs:
// Titan's Bond albedo is 0.27), linear.
constexpr double VEIL_ALBEDO_GAS = 0.6;
constexpr double VEIL_ALBEDO_HAZE = 0.3;
// Glow fainter than this (in the emission map's unit) is left out: ~1e-4 of
// sunlit white, invisible next to it (rock below about 900 K).
constexpr double EMISSION_FLOOR = 1e-4;

double smooth01(double x)
{
    x = std::clamp(x, 0.0, 1.0);
    return x * x * (3 - 2 * x);
}

double luminance(const float *rgb) { return 0.2126 * rgb[0] + 0.7152 * rgb[1] + 0.0722 * rgb[2]; }
constexpr double VEIL_HAZE[3] = {0.80, 0.45, 0.12};   // Titan's butterscotch, as Cassini saw it

float srgb_decode(float v)
{
    return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
}

std::vector<float> directions(int size)
{
    std::vector<float> d(std::size_t(6) * std::size_t(size) * std::size_t(size) * 4);
    std::size_t k = 0;
    for (int f = 0; f < 6; f++)
        for (int j = 0; j < size; j++)
            for (int i = 0; i < size; i++, k += 4) {
                Vec3 v = cube_texel_direction(f, i, j, size);
                d[k] = float(v.x), d[k + 1] = float(v.y), d[k + 2] = float(v.z), d[k + 3] = 0;
            }
    return d;
}

BakedWorld bake_empty(Device &device, int size)
{
    Cube albedo(device, size, Format::RGBA32F), normal(device, size, Format::RGBA32F),
        height(device, size, Format::RGBA32F), orm(device, size, Format::RGBA32F),
        direction(device, size, Format::RGBA32F);
    Kernel::Layout layout;
    layout.written = 5;
    layout.uniforms = 1;
    Kernel empty(device, "empty", layout);
    const float params[4] = {EMPTY_GREY, EMPTY_GREY, EMPTY_GREY, 0.0f};
    Bindings b;
    b.written = {&albedo, &normal, &height, &orm, &direction};
    b.uniforms = {{params, sizeof params}};
    empty.run_faces(b);

    BakedWorld out;
    out.size = size;
    out.albedo = albedo.read();
    out.normal = normal.read();
    out.height = height.read();
    out.orm = orm.read();
    out.direction = direction.read();
    return out;
}

BakedWorld bake_giant(Device &device, const World &world, int size, const BakeOptions &options)
{
    if (size % 2)
        throw std::invalid_argument("a gas giant's face size must be even");
    flow::GiantOptions g = flow::derive_giant(giant_description(world));
    flow::SimParams p;
    flow::apply_options(g.options, p);
    p.supersample = 2;
    p.faceRes = size / 2;
    double share = double(p.faceRes) / 512.0;
    p.particles = options.particles > 0 ? options.particles
                                        : std::max(1000, int(std::lround(GIANT_PARTICLES_AT_512 * share * share)));
    if (options.solver_res > 0) {
        const int r = options.solver_res;
        if (r < 32 || r > 512 || (r & (r - 1)) != 0)
            throw std::invalid_argument("solver resolution must be a power of two from 32 to 512");
        p.solverParams.res = r;
    }
    std::fprintf(stderr, "%s: %s gas giant, %d jets a hemisphere, %d particles\n", world.name.c_str(),
                 g.family.c_str(), g.jets, p.particles);

    flow::Sim sim(device, p);
    const int warmup = options.warmup > 0 ? options.warmup : GIANT_WARMUP;
    for (int done = 0; done < warmup; done += 10) {
        sim.step(std::min(10, warmup - done));
        if (done % 500 == 0)
            sim.build_surface();
    }
    sim.build_surface();
    sim.finish();

    std::vector<float> colour = sim.colour().read(), relief = sim.relief().read(), normal = sim.normal().read();
    BakedWorld out;
    out.size = size;
    const std::size_t n = std::size_t(6) * std::size_t(size) * std::size_t(size);
    out.albedo.resize(n * 4);
    out.normal.resize(n * 4);
    out.height.resize(n * 4);
    out.orm.resize(n * 4);
    out.height_min_m = 1e30;
    out.height_max_m = -1e30;
    for (std::size_t t = 0; t < n; t++) {
        for (int c = 0; c < 3; c++)
            out.albedo[t * 4 + std::size_t(c)] = srgb_decode(colour[t * 4 + std::size_t(c)]);
        out.albedo[t * 4 + 3] = 1;
        for (int c = 0; c < 3; c++)
            out.normal[t * 4 + std::size_t(c)] = normal[t * 4 + std::size_t(c)];
        float h = relief[t] * 1000.0f;   // km to metres
        out.height[t * 4] = h;
        out.height_min_m = std::min(out.height_min_m, double(h));
        out.height_max_m = std::max(out.height_max_m, double(h));
        out.orm[t * 4] = normal[t * 4 + 3];   // occlusion
        out.orm[t * 4 + 1] = 1;               // cloud tops: fully rough
        out.orm[t * 4 + 2] = 0;
    }
    flow::apply_look(out, g.look);
    out.note = g.family + ", " + std::to_string(g.jets) + " jets";

    // A hot giant glows from below its clouds. Between about 1150 and 2200 K
    // they are of rock, thick, their tops near 1100 K whatever lies below
    // (Keating et al. 2019; Gao and Powell 2021): black beside the gas under
    // them, a thousand times brighter in red light, which shows where they part.
    // Cooler, the deck is too deep to hide much; hotter, there is none.
    const flow::GiantDescription desc = giant_description(world);
    auto tk = desc.values.find("temperature");
    const double t_top = tk == desc.values.end() ? 150.0 : tk->second;
    const auto glow_top = blackbody_glow(t_top);
    // A locked giant's own heat map: +-28% at most, hottest east of noon.
    const double swing = 0.28 * p.dayNight, he = p.hotEastDeg * M_PI / 180;
    if (glow_top[0] > EMISSION_FLOOR || blackbody_glow(t_top * (1 + swing))[0] > EMISSION_FLOOR) {
        const std::vector<float> dir = directions(size);
        constexpr double CLOUD_TOP_K = 1100, CLOUD_TAU = 7;   // the depth, over solid cloud: ours
        double mean = 0, mean_h = 0, var = 0, var_h = 0;
        for (std::size_t t = 0; t < n; t++) {
            mean += luminance(&out.albedo[t * 4]);
            mean_h += out.height[t * 4];
        }
        mean /= double(n);
        mean_h /= double(n);
        for (std::size_t t = 0; t < n; t++) {
            var += std::pow(luminance(&out.albedo[t * 4]) - mean, 2);
            var_h += std::pow(out.height[t * 4] - mean_h, 2);
        }
        const double sd = std::sqrt(var / double(n)) + 1e-6, sd_h = std::sqrt(var_h / double(n)) + 1e-3;
        out.emission.resize(n * 4);
        for (std::size_t t = 0; t < n; t++) {
            const double light = luminance(&out.albedo[t * 4]), low = (mean_h - out.height[t * 4]) / sd_h;
            const double dark = std::clamp(1.0 - light / std::max(1.25 * mean, 1e-6), 0.0, 1.0);
            const double trough = std::clamp(low / 2.5 + 0.3, 0.0, 1.0);
            const double gap = std::pow(std::clamp(0.75 * dark + 0.25 * trough, 0.0, 1.0), 2);
            const double noon = dir[t * 4] * std::cos(he) - dir[t * 4 + 2] * std::sin(he);
            const double t_here = t_top * (1 + swing * noon);
            const double rock = smooth01((t_here - 1150) / 150) * (1 - smooth01((t_here - 1900) / 300));
            // Thinnest where the deck is darkest and lowest, a deviation or so below the mean.
            const double thin = 0.75 * (mean - light) / sd + 0.25 * low;
            const double through = std::exp(-CLOUD_TAU * (1 - smooth01((thin + 0.5) / 1.8)));
            const double seen = 0.08 + 0.92 * gap + (through - 0.08 - 0.92 * gap) * rock;
            const auto deep = blackbody_glow(t_here + (340.0 - 300.0 * rock) * gap), top = blackbody_glow(std::min(t_here, CLOUD_TOP_K));
            for (std::size_t k = 0; k < 3; k++)
                out.emission[t * 4 + k] = float(deep[k] * seen + top[k] * rock * (1 - through));
        }
    }
    out.direction = directions(size);
    return out;
}

// What a clear gas `tau` deep (at 550 nm) sends back by scattering alone, linear
// rgb: blue while it is shallow, and nearly white once even red light, which it
// scatters least, comes back out (two-stream, no absorption, asymmetry 0).
std::array<double, 3> deep_clear_sky(double tau)
{
    std::array<double, 3> c;
    constexpr double NM[3] = {610, 550, 465};
    for (std::size_t k = 0; k < 3; k++) {
        const double t = 0.75 * tau * std::pow(550 / NM[k], 4);
        c[k] = t / (1 + t);
    }
    return c;
}

// How much bluer and brighter a hazy world's north is than its mean, now: the
// winds carry haze across the equator each season, so its two halves differ and
// change places every half year, a quarter behind the Sun (Titan's north was 15%
// the brighter at 439 nm in 1994, near its autumn equinox: Lorenz et al. 1997).
// Not where the year is short beside the years the haze takes to move, nor with
// no tilt. No body.season: the seed says when.
double haze_season(const World &world)
{
    const Spin sp = spin(world);
    const double tilt = std::min(std::sin(sp.obliquity_deg * M_PI / 180) / std::sin(26.7 * M_PI / 180), 1.5);
    const double years = sp.year_days / 365.25, slow = 1.17 * years / (years + 5);   // 1 at Titan's 29.5
    const auto shown = world.numbers.find("body.season");
    const double when = shown != world.numbers.end() ? shown->second : (part_seed(world, "weather") % 4096) / 4096.0;
    return 0.075 * tilt * slow * std::sin(2 * M_PI * when);
}

// A deck of haze over the whole world, its two hemispheres `north` apart (haze_season).
BakedWorld plain_veil(int size, double haze_share, const double *clear, double gas_albedo = VEIL_ALBEDO_GAS, double north = 0)
{
    BakedWorld v;
    v.size = size;
    const std::size_t n = std::size_t(6) * std::size_t(size) * std::size_t(size);
    double c[3], lum = 0;
    for (int k = 0; k < 3; k++)
        c[k] = clear[k] + (VEIL_HAZE[k] - clear[k]) * haze_share;
    lum = 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2];
    const double albedo = gas_albedo + (VEIL_ALBEDO_HAZE - gas_albedo) * haze_share;
    v.albedo.resize(n * 4);
    v.normal.resize(n * 4);
    v.orm.resize(n * 4);
    constexpr double BY_COLOUR[3] = {0, 0.4, 1};   // all in the blue, none by 619 nm (Lorenz et al. 2004)
    const std::vector<float> dir = directions(size);
    for (std::size_t t = 0; t < n; t++) {
        const double side = north * haze_share * std::tanh(double(dir[t * 4 + 1]) / 0.2);
        for (int k = 0; k < 3; k++)
            v.albedo[t * 4 + std::size_t(k)] = float(c[k] * albedo / lum * (1 + BY_COLOUR[k] * side));
        v.albedo[t * 4 + 3] = 1;
        v.normal[t * 4 + 2] = 1;
        v.orm[t * 4] = 1, v.orm[t * 4 + 1] = 1;
    }
    return v;
}

// The surface seen through the air: each map the surface's by `visible`, the
// deck's by the rest. The height stays the solid surface's; clouds within the
// air thin with it.
void compose(BakedWorld &surface, const BakedWorld &deck, double visible)
{
    const std::size_t n = surface.albedo.size() / 4;
    const float v = float(visible), w = 1 - v;
    for (std::size_t t = 0; t < n; t++) {
        for (int k = 0; k < 3; k++) {
            std::size_t i = t * 4 + std::size_t(k);
            surface.albedo[i] = v * surface.albedo[i] + w * deck.albedo[i];
            surface.normal[i] = v * surface.normal[i] + w * deck.normal[i];
        }
        float *nm = &surface.normal[t * 4];
        float len = std::sqrt(nm[0] * nm[0] + nm[1] * nm[1] + nm[2] * nm[2]);
        for (int k = 0; k < 3; k++)
            nm[k] /= std::max(len, 1e-6f);
        for (std::size_t k = 0; k < 3; k++)   // the ground's shine and metal are hidden with it
            surface.orm[t * 4 + k] = v * surface.orm[t * 4 + k] + w * deck.orm[t * 4 + k];
        if (!surface.coat.empty())
            surface.coat[t * 4] *= v, surface.coat[t * 4 + 2] *= v;
        if (!surface.clouds.empty())
            surface.clouds[t * 4 + 3] *= v;
    }
    // Glow: the surface's through the air, the deck's own above it.
    if (!surface.emission.empty() || !deck.emission.empty()) {
        surface.emission.resize(n * 4, 0.0f);
        for (std::size_t i = 0; i < n * 4; i++)
            surface.emission[i] = v * surface.emission[i] + (deck.emission.empty() ? 0.0f : w * deck.emission[i]);
    }
}

// The ground's own light crosses the air once, sunlight on the ground twice, and
// clear air scatters blue out of it (Rayleigh's law) and lets red through: lava
// under thick air glows deep red. Folded into the emission map, since a renderer
// dims every colour of it by the same `visible`; at most 30 times, for an air
// nothing shows through anyway. Steam swallows light besides, red most, as
// `steam_cm` of water overhead (steam_per_cm, spectrum.cpp, between its bands).
void redden_glow(BakedWorld &surface, double tau, double haze_share, double visible, double steam_cm)
{
    constexpr double LEAST_SEEN = 1e-6;   // renderers' own floor (tools/globe.py): under it a boosted glow would leak through opaque air
    constexpr double STEAM[3] = {1.2e-4, 7e-5, 3e-5};
    constexpr double COLOUR[3] = {0.51, 1.0, 2.23};   // (550 nm / 650, 550, 450)^4
    for (std::size_t t = 0; t < surface.emission.size(); t += 4)
        for (std::size_t k = 0; k < 3; k++) {
            const double through = tau * (haze_share + (1 - haze_share) * COLOUR[k]) + STEAM[k] * steam_cm;
            surface.emission[t + k] *= float(std::min(std::exp(-through) / std::max(visible, LEAST_SEEN), 30.0));
        }
}

// The world's height and its range moved toward the deck's by `share`.
void shape_to_deck(BakedWorld &surface, const BakedWorld &deck, double share)
{
    const float s = float(share);
    surface.height_min_m = 1e30;
    surface.height_max_m = -1e30;
    for (std::size_t t = 0; t < surface.height.size(); t += 4) {
        float h = (1 - s) * surface.height[t] + s * deck.height[t];
        surface.height[t] = h;
        surface.height_min_m = std::min(surface.height_min_m, double(h));
        surface.height_max_m = std::max(surface.height_max_m, double(h));
    }
}

// Drops an emission map too faint to matter, and notes its brightest value.
void settle_emission(BakedWorld &b)
{
    double m = 0;
    for (std::size_t t = 0; t < b.emission.size(); t += 4)
        m = std::max({m, double(b.emission[t]), double(b.emission[t + 1]), double(b.emission[t + 2])});
    if (m < EMISSION_FLOOR) {
        b.emission.clear();
        m = 0;
    }
    b.emission_max = m;
}

double number(const World &world, const char *key, double fallback)
{
    auto it = world.numbers.find(key);
    return it == world.numbers.end() ? fallback : it->second;
}

}   // namespace

namespace {

bool has_table(const World &world, const char *prefix)
{
    for (const auto &[k, v] : world.numbers)
        if (k.rfind(prefix, 0) == 0)
            return true;
    for (const auto &[k, v] : world.texts)
        if (k.rfind(prefix, 0) == 0)
            return true;
    return false;
}

}   // namespace

// A rocky world's description: its `rock.*` keys, the body's size and
// gravity, and the seed.
rock::RockyDescription rocky_description(const World &world)
{
    rock::RockyDescription d;
    d.seed = part_seed(world, "terrain"), d.crater_seed = part_seed(world, "craters"), d.weather_seed = part_seed(world, "weather");
    d.values = derive_rock_knobs(world);   // explicit keys, below, override
    for (const auto &[k, v] : world.numbers) {
        if (k.rfind("rock.", 0) == 0)
            d.values[k.substr(5)] = v;
        else if (k == "body.radius_km")
            d.values["radius_km"] = v;
        else if (k == "composition.water")
            d.values["water_km"] = v;
        else if (k == "star.insolation")
            d.values["insolation"] = v;
        else if (k == "composition.atmosphere_bar")
            d.values["atmosphere_bar"] = v;
        else if (k == "body.season")
            d.values["season"] = v;
    }
    d.values["gravity"] = surface_gravity(world);
    d.values["life"] = life(world);
    d.values["mean_k"] = mean_surface_k(world);
    d.values["eddy"] = eddy_size(world);
    d.values["lapse"] = lapse_k_per_km(world);
    const Spin sp = spin(world);   // the file's, else the seed's
    d.values["rotation_h"] = sp.rotation_h;
    d.values["obliquity_deg"] = sp.obliquity_deg;
    d.values["tidally_locked"] = sp.locked ? 1.0 : 0.0;
    d.values["basement_plates"] = regime_basement(world) == Regime::Plates ? 1.0 : 0.0;
    d.values["basement_continents"] = regime_basement(world) == Regime::Plates ? tectonics_basement(world) : 0.0;
    d.values["heat"] = heat_now(world);
    const Conditions cond = conditions(world);
    d.values["daily_swing_k"] = std::isfinite(cond.daily_swing_k) ? cond.daily_swing_k : 0.0;
    d.values["year_days"] = sp.year_days;
    d.values["boiling_k"] = cond.boiling_k;
    d.values["wind_ms"] = cond.wind_ms;
    d.values["air_kg_m3"] = d.values["atmosphere_bar"] * 1e5 * gas_of(world).molar_mass * 1e-3 / (8.314 * std::max(cond.mean_k, 1.0));
    if (const MethaneSea m = methane_sea(world); m.km > 0) {   // in water's degrees, from here on
        d.values["methane"] = 1, d.values["water_km"] = m.km;
        d.values["boiling_k"] = m.boils_k * m.to_water;
        for (const char *key : {"mean_k", "lapse", "daily_swing_k"})
            d.values[key] *= m.to_water;
    }
    if (const double shift = brine_shift_k(world); shift > 0) {   // and so for a sea with ammonia in it
        d.values["ammonia"] = 1, d.values["mean_k"] += shift;
        d.values["boiling_k"] = cond.boiling_k > 0 ? brine_boils_k(number(world, "composition.ammonia", 0), cond.boiling_k) + shift : 0;
    }
    if (auto it = world.texts.find("star.spectral_type"); it != world.texts.end() && !it->second.empty())
        d.values["star_temp_k"] = star_temperature_k(it->second, world.name);
    return d;
}

namespace {

}   // namespace

// A giant: one with non-ring giant.* keys, or (physical keys first) a world
// with no rock.* keys that is all envelope. One with part of an envelope is
// rocky, its deck over the ground in step with its share (bake_world).
bool is_giant(const World &world)
{
    // A rocky world may wear a giant's ring keys (giant.ring*) and stay rocky;
    // without a [rock] table, any giant key, rings too, makes a giant.
    const bool rocky = has_table(world, "rock.");
    auto has_giant_body = [&](const auto &m) {
        for (const auto &[k, _] : m)
            if (k.rfind("giant.", 0) == 0 && (!rocky || k.rfind("giant.ring", 0) != 0))
                return true;
        return false;
    };
    return has_giant_body(world.numbers) || has_giant_body(world.flags) || has_giant_body(world.texts) ||
           (!rocky && world.numbers.count("body.radius_km") && envelope_share(world) >= 1);
}
bool is_rocky(const World &world)
{
    // A body with no giant keys and no envelope is a rocky world: its knobs
    // come from its physical keys (derive_rock_knobs).
    return has_table(world, "rock.") || (!is_giant(world) && world.numbers.count("body.radius_km"));
}

flow::GiantDescription giant_description(const World &world, bool derive)
{
    flow::GiantDescription d;
    d.seed = part_seed(world, "weather"), d.ring_seed = world.seed;
    if (derive)
        d.values = derive_giant_knobs(world);   // explicit keys, below, override
    if (const double ring = number(world, "body.ring", 0); derive && ring > 0) {
        // Drawn from the seed in a fixed order; an explicit key, below, overrides.
        uint64_t s = uint64_t(world.seed) ^ 0x72696E67ULL;   // "ring"
        auto draw = [&s](double a, double b) {   // SplitMix64
            uint64_t z = (s += 0x9e3779b97f4a7c15ULL);
            z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL, z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
            return a + (b - a) * double((z ^ (z >> 31)) >> 11) * (1.0 / 9007199254740992.0);
        };
        d.values["rings"] = 1, d.values["ring_tau"] = std::clamp(ring, 0.01, 5.0);
        d.values["ring_inner"] = draw(1.15, 1.9), d.values["ring_width"] = draw(0.3, 1);
        d.values["ring_fill"] = draw(0, 1), d.values["ring_moons"] = std::floor(draw(1, 7));
        d.values["ring_age"] = std::min(physical(world, "body.age_gyr"), std::exp(draw(std::log(0.02), std::log(4.5))));
    }
    for (const auto &[k, v] : world.numbers) {
        if (k.rfind("giant.", 0) == 0)
            d.values[k.substr(6)] = v;
        else if (k == "body.radius_km")
            d.values["radius_km"] = v;
    }
    d.values["rotation_h"] = spin(world).rotation_h;   // the file's, else the seed's
    if (world.numbers.count("body.radius_km"))
        d.values["gravity"] = surface_gravity(world);
    // Physical keys first: without giant.temperature, the cloud tops' from
    // the light received and the heat from inside.
    if (!d.values.count("temperature") && world.numbers.count("star.insolation"))
        d.values["temperature"] = giant_top_k(world);
    auto f = world.texts.find("giant.family");
    if (f != world.texts.end())
        d.family = f->second;
    else if (derive)
        d.family = derive_giant_family(world);
    // How brown sunlight makes hydrogen's haze is measured for the cold giants; in
    // air warmer than Jupiter's nobody knows, so there the seed says.
    double brown = 1;
    if (const auto t = d.values.find("temperature"); derive && t != d.values.end()) {
        const double unknown = smooth01((t->second - 170) / 40);
        uint64_t z = (uint64_t(part_seed(world, "weather")) ^ 0x68617A65ULL) + 0x9e3779b97f4a7c15ULL;   // "haze"; SplitMix64
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL, z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        const double u = double((z ^ (z >> 31)) >> 11) * (1.0 / 9007199254740992.0);
        brown = 1 - unknown * (1 - u * u);
    }
    d.air.organic = brown;
    if (!is_giant(world) && world.numbers.count("body.radius_km")) {
        // Clouds in a rocky world's own air, going over to hydrogen's as it takes on an envelope.
        const double e = envelope_share(world), steam = steam_share(world);
        const Gas &gas = gas_of(world), &h2 = gas_of("h2");
        const double own = (1 - steam) * gas.rayleigh + steam * gas_of("h2o").rayleigh;
        d.air.hydrogen = e;
        d.air.molar_mass = e * h2.molar_mass + (1 - e) * air_molar_mass(world);
        d.air.rayleigh = e + (1 - e) * own / h2.rayleigh;
        d.air.methane = gas.name == std::string("ch4") ? (1 - e) * (1 - steam) : 0;
        d.air.vapour = (1 - e) * vapour_share(world);
        d.air.organic = e * brown + (1 - e) * (1 - steam) * (1 - gas.oxidises / 2.0);
    }
    return d;
}

// A ring, for a world with giant.rings = 1 (fluid_advect's rings.py).
static void add_ring(const World &world, BakedWorld &out)
{
    const flow::GiantDescription desc = giant_description(world);
    const auto rings = desc.values.find("rings");
    if (rings == desc.values.end() || rings->second < 1)
        return;
    out.ring = flow::make_ring(desc);
    std::fprintf(stderr, "%s: ring %.2f to %.2f planet radii, Roche limit %.2f, ice %.2f\n", world.name.c_str(),
                 out.ring.inner, out.ring.outer, out.ring.roche, out.ring.ice);
}

BakedWorld bake_world(Device &device, const World &given, int size, const BakeOptions &options)
{
    const World world = settled(given);
    if (size < 8 || size > 8192)
        throw std::invalid_argument("face size must be 8 to 8192 texels");
    if (is_rocky(world)) {
        rock::RockyStats stats;
        BakedWorld out = rock::bake_rocky(device, rocky_description(world), size, &stats, options.state,
                                          options.held_history.get());
        std::fprintf(stderr, "%s: rocky world, %d craters (down to %.1f km) in %d passes, %d bright\n",
                     world.name.c_str(), stats.craters, stats.smallest_km, stats.levels, stats.bright);
        out.sea_level_m = 1000 * stats.sea_level_km, out.sea_share = stats.ocean_share;
        if (stats.ocean_share > 0)
            std::fprintf(stderr, "%s: sea level %.2f km, %.0f%% of the world under water\n", world.name.c_str(),
                         stats.sea_level_km, 100 * stats.ocean_share);
        if (stats.climate_mean_k > 0) {   // the climate model ran
            char note[96];
            std::snprintf(note, sizeof note, "mean %.0f K, ice %.0f%%, land ice %.2f km", stats.climate_mean_k,
                          100 * stats.ice_share, stats.land_ice_km);
            out.note = note;
            std::fprintf(stderr, "%s: climate %s\n", world.name.c_str(), note);
        }
        // A large world keeps a hydrogen envelope (a sub-Neptune): it hides
        // the ground in step with its share (seen through 1 - e of it), and
        // the world's shape becomes its cloud deck's as it grows.
        const Visibility vis = surface_visibility(world);
        const double env = vis.envelope, tau = vis.tau, visible = vis.visible;
        if (env > 0)
            std::fprintf(stderr, "%s: hydrogen envelope %.2f\n", world.name.c_str(), env);
        if (visible < VEIL_SKIPPED_ABOVE) {
            // The sky with no cloud in it: the gas's own colour, and deep steam's from its spectrum.
            std::array<double, 3> veil;
            double veil_albedo = VEIL_ALBEDO_GAS;
            std::copy(gas_of(world).veil, gas_of(world).veil + 3, veil.begin());
            // The gases that only scatter: what they send back (deep_clear_sky), over the cover it is
            // seen by, for about half of what thin air scatters goes on down to the ground.
            const std::string gas = gas_of(world).name;
            if (gas.empty() || gas == "n2" || gas == "o2" || gas == "co2") {
                const double clear_tau = tau * (1 - vis.haze_share);
                if (clear_tau > 1e-6) {
                    veil = deep_clear_sky(clear_tau);
                    for (double &c : veil)
                        c /= 1 - std::exp(-2 * clear_tau);
                    veil_albedo = 0.2126 * veil[0] + 0.7152 * veil[1] + 0.0722 * veil[2];
                }
            }
            if (const double vapour = vapour_share(world); vapour > 0) {
                flow::SpectrumWorld sky{mean_surface_k(physical(world, "star.insolation"), 0), surface_gravity(world),
                                        physical(world, "body.radius_km"), 0, {0, 18, 1, 0, 0, 1}};
                sky.air.rayleigh = gas_of("h2o").rayleigh / gas_of("h2").rayleigh;
                const auto clear = flow::spectrum_colours(sky, "water").clear;
                for (std::size_t c = 0; c < 3; c++)
                    veil[c] += (clear[c] - veil[c]) * vapour;
                const double lum = 0.2126 * clear[0] + 0.7152 * clear[1] + 0.0722 * clear[2];
                veil_albedo += (lum - veil_albedo) * vapour;
            }
            bool flow = (is_giant(world) || env > 0 || deck_weight(world) > 0) && visible < DECK_SKIPPED_ABOVE;
            BakedWorld deck = flow ? bake_giant(device, world, size, options)
                                   : plain_veil(size, vis.haze_share, veil.data(), veil_albedo, haze_season(world));
            // Under a thin envelope what is seen over the ground is mostly
            // the air's own veil, as with none: the deck comes in by its share.
            const double by_deck = env > 0 && !is_giant(world)
                                       ? std::max(env / (1 - visible), smooth01(deck_weight(world) / 0.1))
                                       : 1.0;
            if (flow && by_deck < 1)
                compose(deck, plain_veil(size, vis.haze_share, veil.data(), veil_albedo, haze_season(world)), by_deck);
            if (env < 1)
                redden_glow(out, tau, vis.haze_share, visible / (1 - env),
                            vapour_share(world) * physical(world, "composition.atmosphere_bar") * 1e4 / surface_gravity(world));
            if (options.bake_down) {
                compose(out, deck, visible);
                if (env > 0 && !deck.height.empty())
                    shape_to_deck(out, deck, env);
            } else {
                // The surface stays as it is; the air is a layer over it.
                settle_emission(deck);
                out.air = std::make_shared<BakedWorld>(std::move(deck));
                out.air_cover = 1 - visible;
            }
            char buf[80];
            std::snprintf(buf, sizeof buf, ", surface %.0f%% seen through %s", 100 * visible,
                          flow ? "the cloud deck" : "a veil");
            out.note += buf;
            std::fprintf(stderr, "%s: optical depth %.3g, surface %.1f%% visible\n", world.name.c_str(), tau,
                         100 * visible);
        }
        out.direction = directions(size);
        settle_emission(out);
        add_ring(world, out);
        return out;
    }
    if (is_giant(world)) {
        BakedWorld out = bake_giant(device, world, size, options);
        settle_emission(out);
        add_ring(world, out);
        return out;
    }
    return bake_empty(device, size);
}

}   // namespace ecumene
