#include "rock/hotspots.hpp"

#include <algorithm>
#include <cmath>

namespace ecumene::rock {

namespace {

// Earth has about 40 hotspots, 8 or so with long chains (Courtillot et al. 2003).
constexpr double CHAINS_EARTH = 9, EARTH_KM = 6371;
constexpr double SPACING_KM = 130;                // between volcanoes: what the bending plate allows (Hawaii ~100-150)
constexpr double PEAK_KM = 8.5, RADIUS_KM = 110;   // Mauna Loa and Kea: ~9 km over the floor, ~200 km across the base
constexpr double BUILD_MYR = 2;                   // the shield stage, about 1 Myr, over a few of the history's steps
constexpr double SINK_SHARE = 0.35, SINK_MYR = 12;   // the plate sagging, then cooling off the swell: Kauai's 5 Myr an island, 12 an atoll
constexpr uint32_t HOTSPOT_SEED = 0x686F7473u;    // "hots"

double smooth01(double x)
{
    x = std::clamp(x, 0.0, 1.0);
    return x * x * (3 - 2 * x);
}

struct Stream {   // splitmix64
    uint64_t s;
    double uniform()
    {
        uint64_t z = (s += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return double((z ^ (z >> 31)) >> 11) * (1.0 / 9007199254740992.0);
    }
    double normal() { return std::sqrt(-2 * std::log(1 - uniform())) * std::cos(2 * M_PI * uniform()); }
};

double dot(const Vec3 &a, const Vec3 &b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 cross(const Vec3 &a, const Vec3 &b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
Vec3 unit(const Vec3 &v)
{
    const double l = std::max(std::sqrt(dot(v, v)), 1e-12);
    return {v.x / l, v.y / l, v.z / l};
}

// p turned by `a` about the unit axis k.
Vec3 turned(const Vec3 &p, const Vec3 &k, double a)
{
    const Vec3 x = cross(k, p);
    const double c = std::cos(a), s = std::sin(a), d = dot(k, p) * (1 - c);
    return {p.x * c + x.x * s + k.x * d, p.y * c + x.y * s + k.y * d, p.z * c + x.z * s + k.z * d};
}

std::size_t texel_at(const Grid &g, const Vec3 &d)
{
    const FacePoint p = cube_face_point(d);
    const int n = g.n, i = std::clamp(int((p.a * 0.5 + 0.5) * n), 0, n - 1), j = std::clamp(int((p.b * 0.5 + 0.5) * n), 0, n - 1);
    return (std::size_t(p.face) * std::size_t(n) + std::size_t(j)) * std::size_t(n) + std::size_t(i);
}

// How high it stands, of its peak, `since` Myr after it began.
double standing(double since)
{
    if (since <= 0)
        return 0;
    return smooth01(since / BUILD_MYR) - SINK_SHARE * (1 - std::exp(-std::max(0.0, since - BUILD_MYR) / SINK_MYR));
}

// f(texel, share of the peak) over a volcano's cone: steep to its base, a broad top.
template <class F> void over_cone(const Grid &g, const Seamount &m, F f)
{
    const std::size_t from = texel_at(g, m.c);
    std::vector<uint32_t> todo{uint32_t(from)}, seen{uint32_t(from)};
    while (!todo.empty()) {
        const uint32_t t = todo.back();
        todo.pop_back();
        const double x = std::acos(std::clamp(dot(g.dir[t], m.c), -1.0, 1.0)) / m.radius_rad;
        if (x >= 1 && t != from)
            continue;
        f(std::size_t(t), std::pow(1 - std::min(x, 0.9), 1.2));
        for (int k = 0; k < g.nbn[t]; k++) {
            const uint32_t u = g.nb[std::size_t(t) * 8 + std::size_t(k)];
            if (std::find(seen.begin(), seen.end(), u) == seen.end())
                seen.push_back(u), todo.push_back(u);
        }
    }
}

}   // namespace

std::vector<Seamount> hotspot_trails(const Plates &p, const Grid &g, uint32_t seed, double continents, double gravity,
                                     double span_myr)
{
    std::vector<Seamount> out;
    if (p.plate.empty() || continents <= 0)
        return out;
    Stream rng{uint64_t(seed ^ HOTSPOT_SEED) * 0x2545F4914F6CDD1Dull + 1};
    const double R = g.radius_km, area = R * R / (EARTH_KM * EARTH_KM);
    const int count = std::clamp(int(std::lround(CHAINS_EARTH * area * smooth01(continents / 0.8))), 1, 40);
    for (int k = 0; k < count; k++) {
        const Vec3 h = unit({rng.normal(), rng.normal(), rng.normal()});
        const double strength = std::clamp(std::exp(0.3 * rng.normal() - 0.05), 0.5, 1.15);
        const double oldest = span_myr * (0.2 + 0.8 * rng.uniform());   // when the plume rose
        const uint16_t id = p.id[texel_at(g, h)];
        const Plate &q = p.plate[id];
        const Vec3 v = velocity(q, h, R);
        const double speed = std::max(std::sqrt(dot(v, v)), 1.0), every = SPACING_KM / speed;
        for (double age = every * rng.uniform(); age < oldest; age += every * (0.7 + 0.6 * rng.uniform())) {
            Vec3 c = turned(h, q.euler_pole, q.rate_rad_myr * age);
            if (p.id[texel_at(g, c)] != id)
                break;   // carried past the plate's edge: down a trench, or another plate's by now
            // Off the line a little, as a plume's melt finds its way up.
            c = unit({c.x + 25 / R * rng.normal(), c.y + 25 / R * rng.normal(), c.z + 25 / R * rng.normal()});
            const double puff = strength * (0.65 + 0.35 * rng.uniform());
            if (p.land[texel_at(g, c)] > 0.1f)
                continue;
            Seamount m;
            m.c = c, m.hotspot = k, m.age_myr = age;
            m.peak_km = PEAK_KM * std::min(9.81 / std::max(gravity, 0.1), 2.0) * puff;
            m.radius_rad = RADIUS_KM * (0.6 + 0.5 * puff) / R;
            out.push_back(m);
        }
    }
    return out;
}

void hotspot_uplift(const Grid &g, const std::vector<Seamount> &s, double t_myr, double dt_myr, double span_myr,
                    std::vector<float> &u)
{
    for (const Seamount &m : s) {
        // Its birth, on the history's clock; the youngest have finished growing by its end.
        const double born = span_myr - m.age_myr - BUILD_MYR;
        const double grown = (standing(t_myr + dt_myr - born) - standing(t_myr - born)) / dt_myr;
        if (grown == 0)
            continue;
        over_cone(g, m, [&](std::size_t t, double share) { u[t] = float(u[t] + m.peak_km * share * grown); });
    }
}

void hotspot_basalt(const Grid &g, const std::vector<Seamount> &s, double span_myr, RockState &state)
{
    for (std::size_t k = s.size(); k-- > 0;)   // the older of a chain first
        over_cone(g, s[k], [&](std::size_t t, double share) {
            lay_down(state, t, Rock::Basalt, s[k].peak_km * share, span_myr - s[k].age_myr);
        });
}

}   // namespace ecumene::rock
