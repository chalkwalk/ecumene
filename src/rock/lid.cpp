#include "rock/lid.hpp"

#include <algorithm>
#include <cmath>

namespace ecumene::rock {

namespace {

constexpr double MARS_RADIUS_KM = 3390, MARS_GRAVITY = 3.71;
constexpr double HIGHEST_EARTH_KM = 9;   // history.cpp's: what rock holds up at Earth's gravity
// Plumes: Mars's vigour (~5) gives two rises (Tharsis, Elysium); bigger
// worlds hold more, smaller ones (Venus has ~9 large volcanic rises).
constexpr double PLUMES_PER_VIGOUR = 0.4, PLUMES_MAX = 24, VIGOUR_MARS = 5, VIGOUR_CAP = 1.6;
// Tharsis: a swell ~8-10 km high and ~5000 km across (Phillips et al. 2001);
// its volcanoes ~15-22 km tall and ~300-600 km across (Olympus Mons).
constexpr double SWELL_MARS_KM = 8, SWELL_HALF_KM = 2200, GROW_MYR = 400;
constexpr double VOLCANO_MARS_KM = 16, VOLCANO_RADIUS_KM = 250;
constexpr uint32_t PLUME_SEED = 0x706C756Du;   // "plum"

double smooth01(double x)
{
    x = std::clamp(x, 0.0, 1.0);
    return x * x * (3 - 2 * x);
}

double dot(const Vec3 &a, const Vec3 &b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

Vec3 unit(const Vec3 &v)
{
    const double l = std::sqrt(dot(v, v));
    return {v.x / l, v.y / l, v.z / l};
}

double angle(const Vec3 &a, const Vec3 &b) { return std::acos(std::clamp(dot(a, b), -1.0, 1.0)); }

// A small deterministic stream (splitmix64).
struct Stream {
    uint64_t s;
    double uniform()
    {
        uint64_t z = (s += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return double((z ^ (z >> 31)) >> 11) * (1.0 / 9007199254740992.0);
    }
    double normal() { return std::sqrt(-2 * std::log(1 - uniform())) * std::cos(2 * M_PI * uniform()); }
    Vec3 direction() { return unit({normal(), normal(), normal()}); }
};

double highest_km(double gravity) { return std::clamp(HIGHEST_EARTH_KM * 9.81 / std::max(gravity, 0.1), 5.0, 30.0); }

// The swells' share grown by time t: fast early, slower later.
double swell_share(double t, double from)
{
    const double span = HISTORY_SPAN_MYR - from, e = std::clamp(t, from, HISTORY_SPAN_MYR) - from;
    return (1 - std::exp(-e / GROW_MYR)) / (1 - std::exp(-span / GROW_MYR));
}

// The volcanoes' share erupted by time t: steady to the present.
double volcano_share(double t, double from)
{
    return (std::clamp(t, from, HISTORY_SPAN_MYR) - from) / (HISTORY_SPAN_MYR - from);
}

}   // namespace

std::vector<Plume> make_plumes(uint32_t seed, double plumes, double radius_km, double gravity, double from_myr)
{
    std::vector<Plume> out;
    if (plumes <= 0)
        return out;
    const double size = radius_km / MARS_RADIUS_KM;
    int count = int(std::lround(PLUMES_PER_VIGOUR * plumes * size * size));
    if (plumes >= 2)
        count = std::max(count, 1);
    count = std::min(count, int(PLUMES_MAX));
    const double strength = std::min(plumes / VIGOUR_MARS, VIGOUR_CAP);
    const double highest = highest_km(gravity), g_scale = MARS_GRAVITY / std::max(gravity, 0.1);
    Stream rng{uint64_t(seed ^ PLUME_SEED) * 0x2545F4914F6CDD1Dull + 1};
    for (int i = 0; i < count; i++) {
        Plume p;
        p.c = rng.direction();
        const double w = std::exp(-0.8 * i) * (0.7 + 0.6 * rng.uniform());   // the first is the greatest
        p.vigour = w * strength;
        p.from_myr = from_myr;
        p.swell_km = std::min(SWELL_MARS_KM * g_scale * std::min(size, 1.0) * strength * w, 0.5 * highest);
        p.width_rad = std::min(SWELL_HALF_KM * std::sqrt(w) * std::min(size, 1.0) / radius_km, 0.9);
        // Its volcanoes: in a line across the summit, as over a plume the
        // lid drifts on slowly.
        const int vents = 1 + int(std::lround(2 * w * strength));
        Vec3 line = rng.direction();
        const double along = dot(line, p.c);
        line = unit({line.x - along * p.c.x, line.y - along * p.c.y, line.z - along * p.c.z});
        for (int k = 0; k < vents; k++) {
            Vent v;
            const double off = 0.35 * p.width_rad * (k - (vents - 1) / 2.0) + 0.05 * p.width_rad * rng.normal();
            v.c = unit({p.c.x + line.x * off, p.c.y + line.y * off, p.c.z + line.z * off});
            v.radius_rad = std::min(VOLCANO_RADIUS_KM * std::sqrt(w) * std::min(size, 1.0) * (0.6 + 0.6 * rng.uniform()) /
                                        radius_km,
                                    0.3);
            v.peak_km = std::max(0.0, std::min(VOLCANO_MARS_KM * g_scale * std::min(size, 1.0) * strength * w *
                                                   (0.6 + 0.5 * rng.uniform()),
                                               highest - p.swell_km));
            p.vents.push_back(v);
        }
        out.push_back(p);
    }
    return out;
}

PlumeField plume_field(const Grid &g, const std::vector<Plume> &p)
{
    PlumeField f;
    f.swell.assign(g.dir.size(), 0.0f);
    f.volcano.assign(g.dir.size(), 0.0f);
    if (!p.empty())
        f.from_myr = p[0].from_myr;
    for (std::size_t t = 0; t < g.dir.size(); t++) {
        double s = 0, v = 0;
        for (const Plume &pl : p) {
            const double x = angle(g.dir[t], pl.c) / pl.width_rad;
            if (x < 4)
                s += pl.swell_km * std::exp(-x * x);
            for (const Vent &vt : pl.vents) {
                const double y = angle(g.dir[t], vt.c) / vt.radius_rad;
                if (y < 1)   // a broad shield: gentle flanks, a flatter top
                    v = std::max(v, vt.peak_km * std::pow(1 - y, 1.4) * (1 - 0.1 * smooth01((0.12 - y) / 0.06)));
            }
        }
        f.swell[t] = float(s);
        f.volcano[t] = float(v);
    }
    return f;
}

std::vector<float> plume_uplift(const PlumeField &f, double t_myr, double dt_myr)
{
    const double ds = (swell_share(t_myr + dt_myr, f.from_myr) - swell_share(t_myr, f.from_myr)) / dt_myr;
    const double dv = (volcano_share(t_myr + dt_myr, f.from_myr) - volcano_share(t_myr, f.from_myr)) / dt_myr;
    std::vector<float> r(f.swell.size());
    for (std::size_t t = 0; t < r.size(); t++)
        r[t] = float(f.swell[t] * ds + f.volcano[t] * dv);
    return r;
}

std::vector<float> plume_uplift(const Grid &g, const std::vector<Plume> &p, double t_myr, double dt_myr)
{
    return plume_uplift(plume_field(g, p), t_myr, dt_myr);
}

void erupt(const PlumeField &f, RockState &state, double from_myr, double to_myr)
{
    const double last = to_myr - 0.1 * (to_myr - from_myr);
    for (std::size_t t = 0; t < f.volcano.size(); t++)
        if (f.volcano[t] > 0.01f)
            lay_down(state, t, Rock::Basalt, f.volcano[t], last);
}

}   // namespace ecumene::rock
