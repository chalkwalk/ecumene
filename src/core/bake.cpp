#include "core/bake.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cmath>
#include <cstdio>
#include <stdexcept>

#include "core/cube.hpp"
#include "core/derive.hpp"
#include "core/glow.hpp"
#include "flow/giant.hpp"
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

double luminance(const float *rgb) { return 0.2126 * rgb[0] + 0.7152 * rgb[1] + 0.0722 * rgb[2]; }
constexpr double VEIL_GAS[3] = {0.45, 0.62, 1.0};   // Rayleigh: the sky's blue seen from above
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

    // A hot giant glows from below its clouds: thick high silicate clouds block
    // the interior (dark silhouettes on the night side), while deep clear belt
    // breaks expose hotter atmospheric layers (+340 K) glowing incandescent red-orange.
    const flow::GiantDescription desc = giant_description(world);
    auto tk = desc.values.find("temperature");
    const double t_top = tk == desc.values.end() ? 150.0 : tk->second;
    const auto glow_top = blackbody_glow(t_top);
    if (glow_top[0] > EMISSION_FLOOR) {
        double mean = 0, mean_h = 0, var_h = 0;
        for (std::size_t t = 0; t < n; t++) {
            mean += luminance(&out.albedo[t * 4]);
            mean_h += out.height[t * 4];
        }
        mean /= double(n);
        mean_h /= double(n);
        for (std::size_t t = 0; t < n; t++) {
            double dh = out.height[t * 4] - mean_h;
            var_h += dh * dh;
        }
        const double sd_h = std::sqrt(var_h / double(n)) + 1e-3;
        out.emission.resize(n * 4);
        for (std::size_t t = 0; t < n; t++) {
            const double dark = std::clamp(1.0 - luminance(&out.albedo[t * 4]) / std::max(1.25 * mean, 1e-6), 0.0, 1.0);
            const double trough = std::clamp((mean_h - out.height[t * 4]) / (2.5 * sd_h) + 0.3, 0.0, 1.0);
            const double thin = std::clamp(0.75 * dark + 0.25 * trough, 0.0, 1.0);
            const double gap = thin * thin;
            const auto g_deep = blackbody_glow(t_top + 340.0 * gap);
            const double atten = 0.08 + 0.92 * gap;
            for (int k = 0; k < 3; k++)
                out.emission[t * 4 + std::size_t(k)] = float(g_deep[std::size_t(k)] * atten);
        }
    }
    out.direction = directions(size);
    return out;
}

// A deck of uniform haze over the whole world.
BakedWorld plain_veil(int size, double haze_share)
{
    BakedWorld v;
    v.size = size;
    const std::size_t n = std::size_t(6) * std::size_t(size) * std::size_t(size);
    double c[3], lum = 0;
    for (int k = 0; k < 3; k++)
        c[k] = VEIL_GAS[k] + (VEIL_HAZE[k] - VEIL_GAS[k]) * haze_share;
    lum = 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2];
    const double albedo = VEIL_ALBEDO_GAS + (VEIL_ALBEDO_HAZE - VEIL_ALBEDO_GAS) * haze_share;
    v.albedo.resize(n * 4);
    v.normal.resize(n * 4);
    v.orm.resize(n * 4);
    for (std::size_t t = 0; t < n; t++) {
        for (int k = 0; k < 3; k++)
            v.albedo[t * 4 + std::size_t(k)] = float(c[k] * albedo / lum);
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
        surface.orm[t * 4] = v * surface.orm[t * 4] + w * deck.orm[t * 4];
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

// The effective temperature, K, of a star of spectral type t ("M3", "G2",
// "DA2"); the subclass is 0 to 9, 5 if missing. Brown dwarfs (L, T, Y) are
// cooler than any M; a white dwarf's number is 50400 K over its temperature.
// The plants' range ends at 2400 K and 15000 K (rock.star_temp_k). A type it
// can't read is the Sun's, said so.
static double star_temperature_k(const std::string &t, const std::string &world_name)
{
    const char c = char(std::toupper(static_cast<unsigned char>(t[0])));
    std::size_t at = 1;
    if (c == 'D')   // DA, DB, DC, DO, DQ, DZ: the second letter, then the number
        while (at < t.size() && std::isalpha(static_cast<unsigned char>(t[at])))
            at++;
    double sub = -1;
    if (at < t.size() && std::isdigit(static_cast<unsigned char>(t[at])))
        sub = std::strtod(t.c_str() + at, nullptr);
    const double f = sub < 0 ? 5.0 / 9.0 : std::clamp(sub, 0.0, 9.5) / 9.0;
    switch (c) {
    case 'O': return 15000.0;   // past the plants' range: as hot as it goes
    case 'B': return 15000.0;
    case 'A': return 9500.0 - 2000.0 * f;
    case 'F': return 7300.0 - 1300.0 * f;
    case 'G': return 5950.0 - 650.0 * f;
    case 'K': return 5250.0 - 1350.0 * f;
    case 'M': return 3850.0 - 1450.0 * f;
    case 'L': case 'T': case 'Y': return 2400.0;   // brown dwarfs: the coolest the plants know
    case 'D': return std::clamp(sub > 0 ? 50400.0 / sub : 10000.0, 2400.0, 15000.0);
    default: break;
    }
    std::fprintf(stderr, "%s: star.spectral_type \"%s\" not understood (O B A F G K M L T Y, or D for a white dwarf); the Sun's 5778 K\n",
                 world_name.c_str(), t.c_str());
    return 5778.0;
}

}   // namespace

// A rocky world's description: its `rock.*` keys, the body's size and
// gravity, and the seed.
rock::RockyDescription rocky_description(const World &world)
{
    rock::RockyDescription d;
    d.seed = world.seed;
    d.values = derive_rock_knobs(world);   // explicit keys, below, override
    for (const auto &[k, v] : world.numbers) {
        if (k.rfind("rock.", 0) == 0)
            d.values[k.substr(5)] = v;
        else if (k == "body.radius_km")
            d.values["radius_km"] = v;
        else if (k == "body.gravity")
            d.values["gravity"] = v;
        else if (k == "composition.water")
            d.values["water_km"] = v;
        else if (k == "star.insolation")
            d.values["insolation"] = v;
        else if (k == "body.rotation_hours")
            d.values["rotation_h"] = v;
        else if (k == "composition.atmosphere_bar")
            d.values["atmosphere_bar"] = v;
        else if (k == "body.obliquity_deg")
            d.values["obliquity_deg"] = v;
        else if (k == "body.season")
            d.values["season"] = v;
    }
    if (auto it = world.flags.find("body.tidally_locked"); it != world.flags.end() && it->second)
        d.values["tidally_locked"] = 1.0;
    if (auto it = world.texts.find("star.spectral_type"); it != world.texts.end() && !it->second.empty())
        d.values["star_temp_k"] = star_temperature_k(it->second, world.name);
    return d;
}

namespace {

}   // namespace

// A giant: one with non-ring giant.* keys, or (physical keys first) a world
// with no rock.* keys that is large enough to keep a hydrogen envelope.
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
           (!rocky && envelope_share(number(world, "body.radius_km", 0)) > 0);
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
    d.seed = world.seed;
    if (derive)
        d.values = derive_giant_knobs(world);   // explicit keys, below, override
    for (const auto &[k, v] : world.numbers) {
        if (k.rfind("giant.", 0) == 0)
            d.values[k.substr(6)] = v;
        else if (k == "body.radius_km")
            d.values["radius_km"] = v;
        else if (k == "body.rotation_hours")
            d.values["rotation_h"] = v;
        else if (k == "body.gravity")
            d.values["gravity"] = v;
    }
    // Physical keys first: without giant.temperature, the cloud tops' from
    // the light received (375 K x insolation^(1/4): Jupiter 164 K, Neptune
    // 68 K, a hot Jupiter at 1000x Earth's 2100 K; internal heat is in the
    // constant).
    auto ins = world.numbers.find("star.insolation");
    if (!d.values.count("temperature") && ins != world.numbers.end())
        d.values["temperature"] = giant_top_k(ins->second);
    auto f = world.texts.find("giant.family");
    if (f != world.texts.end())
        d.family = f->second;
    else if (derive)
        d.family = derive_giant_family(world);
    return d;
}

// A ring, for a world with giant.rings = 1 (fluid_advect's rings.py).
static void add_ring(const World &world, BakedWorld &out)
{
    if (number(world, "giant.rings", 0) < 1)
        return;
    out.ring = flow::make_ring(giant_description(world));
    std::fprintf(stderr, "%s: ring %.2f to %.2f planet radii, Roche limit %.2f, ice %.2f\n", world.name.c_str(),
                 out.ring.inner, out.ring.outer, out.ring.roche, out.ring.ice);
}

BakedWorld bake_world(Device &device, const World &world, int size, const BakeOptions &options)
{
    if (size < 8 || size > 8192)
        throw std::invalid_argument("face size must be 8 to 8192 texels");
    if (is_rocky(world)) {
        rock::RockyStats stats;
        BakedWorld out = rock::bake_rocky(device, rocky_description(world), size, &stats);
        std::fprintf(stderr, "%s: rocky world, %d craters (down to %.1f km) in %d passes, %d bright\n",
                     world.name.c_str(), stats.craters, stats.smallest_km, stats.levels, stats.bright);
        if (stats.ocean_share > 0)
            std::fprintf(stderr, "%s: sea level %.2f km, %.0f%% of the world under water\n", world.name.c_str(),
                         stats.sea_level_km, 100 * stats.ocean_share);
        // A large world keeps a hydrogen envelope (a sub-Neptune): it hides
        // the ground in step with its share (seen through 1 - e of it), and
        // the world's shape becomes its cloud deck's as it grows.
        const Visibility vis = surface_visibility(world);
        const double env = vis.envelope, tau = vis.tau, visible = vis.visible;
        if (env > 0)
            std::fprintf(stderr, "%s: hydrogen envelope %.2f\n", world.name.c_str(), env);
        if (visible < VEIL_SKIPPED_ABOVE) {
            bool flow = (is_giant(world) || env > 0 || deck_weight(world) > 0) && visible < DECK_SKIPPED_ABOVE;
            BakedWorld deck = flow ? bake_giant(device, world, size, options)
                                   : plain_veil(size, vis.haze_share);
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
