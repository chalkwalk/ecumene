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

void erupt(const PlumeField &f, RockState &state, double from_myr, double to_myr, std::vector<float> *h, int n,
           const std::vector<uint8_t> *open)
{
    const double last = to_myr - 0.1 * (to_myr - from_myr);
    // Lava plains over the inner swell (Tharsis's Hesperian and Amazonian
    // flows): the oldest at their edge, from when the plume began, the
    // youngest by the summits; they fill the lows they cover, so old craters
    // under them go (ghosts at most).
    double top = 0;
    for (float s : f.swell)
        top = std::max(top, double(s));
    const std::vector<float> calm = h && top > 0 ? box_faces(*h, n, std::max(3, n / 32) | 1) : std::vector<float>{};
    for (std::size_t t = 0; t < f.swell.size() && top > 0; t++) {
        const double s = f.swell[t] / top, plains = smooth01((s - 0.3) / 0.3);
        if (plains <= 0.01 || (open && (*open)[t]))
            continue;   // (the canyon stays open: the plains lap around it)
        lay_down(state, t, Rock::Basalt, 0.3 * plains, from_myr + (last - from_myr) * smooth01((s - 0.3) / 0.7));
        if (h)
            (*h)[t] += float(plains * std::max(0.0, double(calm[t]) - (*h)[t]));
    }
    for (std::size_t t = 0; t < f.volcano.size(); t++)
        if (f.volcano[t] > 0.01f)
            lay_down(state, t, Rock::Basalt, f.volcano[t], last);
}

namespace {

// A point `r` radians from c toward the tangent direction u.
Vec3 toward(const Vec3 &c, const Vec3 &u, double r)
{
    return unit({c.x * std::cos(r) + u.x * std::sin(r), c.y * std::cos(r) + u.y * std::sin(r),
                 c.z * std::cos(r) + u.z * std::sin(r)});
}

// Two tangent directions at c.
void tangents(const Vec3 &c, Vec3 &e1, Vec3 &e2)
{
    const Vec3 a = std::abs(c.y) < 0.9 ? Vec3{0, 1, 0} : Vec3{1, 0, 0};
    const double d = dot(a, c);
    e1 = unit({a.x - d * c.x, a.y - d * c.y, a.z - d * c.z});
    e2 = {c.y * e1.z - c.z * e1.y, c.z * e1.x - c.x * e1.z, c.x * e1.y - c.y * e1.x};
}

Vec3 azimuth(const Vec3 &e1, const Vec3 &e2, double phi)
{
    return {e1.x * std::cos(phi) + e2.x * std::sin(phi), e1.y * std::cos(phi) + e2.y * std::sin(phi),
            e1.z * std::cos(phi) + e2.z * std::sin(phi)};
}

constexpr double PATH_STEP_RAD = 0.012;
constexpr uint32_t CRACK_SEED = 0x6372616Bu;   // "crak"

}   // namespace

double elastic_lid_km(double heat, double gravity, double radius_km)
{
    (void)gravity, (void)radius_km;
    return std::clamp(20 + 160 * (1 - heat), 20.0, 200.0);
}

void load_fractures(const Grid &g, const std::vector<Plume> &p, double te_km, double gravity, double life_myr,
                    uint32_t seed, std::vector<Fracture> *out)
{
    (void)gravity;
    Stream rng{uint64_t(seed ^ CRACK_SEED) * 0x9E3779B97F4A7C15ull + 7};
    const double R = g.radius_km;
    // A graben's width from the faulted layer's depth (its faults dip ~60 deg).
    const double width = std::clamp(0.04 * te_km, 1.5, 8.0);
    for (const Plume &pl : p) {
        Vec3 e1, e2;
        tangents(pl.c, e1, e2);
        const double W = pl.width_rad;
        const int radial = int(std::lround(60 * pl.vigour)), ring = int(std::lround(15 * pl.vigour));
        for (int k = 0; k < radial; k++) {
            Fracture f;
            f.kind = Fracture::Kind::Graben;
            f.width_km = width * (0.7 + 0.6 * rng.uniform());
            f.throw_km = (0.15 + 0.6 * rng.uniform()) * std::min(pl.swell_km / 8, 1.5);
            f.age_myr = life_myr * (0.6 + 0.35 * rng.uniform());   // while the swell grew
            double phi = 2 * M_PI * rng.uniform();
            const double r0 = W * (0.5 + 0.4 * rng.uniform()), r1 = W * (1.3 + 0.7 * rng.uniform());
            for (double r = r0; r <= r1; r += PATH_STEP_RAD) {
                f.path.push_back(toward(pl.c, azimuth(e1, e2, phi), r));
                phi += 0.15 * PATH_STEP_RAD / std::max(std::sin(r), 0.05) * rng.normal();   // a little wander
            }
            if (f.path.size() >= 2)
                out->push_back(std::move(f));
        }
        for (int k = 0; k < ring; k++) {
            Fracture f;
            f.kind = Fracture::Kind::Graben;
            f.width_km = width * (0.7 + 0.6 * rng.uniform());
            f.throw_km = (0.1 + 0.4 * rng.uniform()) * std::min(pl.swell_km / 8, 1.5);
            f.age_myr = life_myr * (0.55 + 0.35 * rng.uniform());
            const double r = W * (2.1 + 0.5 * rng.uniform());
            const double phi0 = 2 * M_PI * rng.uniform(), span = (0.3 + 0.7 * rng.uniform()) * 600 / (R * std::sin(r));
            const double phase = 2 * M_PI * rng.uniform();   // a slow wobble, not a jitter
            for (double phi = phi0; phi <= phi0 + span; phi += PATH_STEP_RAD / std::max(std::sin(r), 0.05))
                f.path.push_back(toward(pl.c, azimuth(e1, e2, phi), r + 0.03 * W * std::sin(phase + 3 * phi)));
            if (f.path.size() >= 2)
                out->push_back(std::move(f));
        }
    }
}

void open_canyon(const Grid &g, std::vector<float> &h, const std::vector<Plume> &p, double rift, double te_km,
                 uint32_t seed, double life_myr, std::vector<Fracture> *out)
{
    if (rift <= 0 || p.empty())
        return;
    const Plume &pl = p[0];
    // Extension on the flank grows with the swell's height; a low one cracks
    // in grabens alone.
    const double ext = smooth01((pl.swell_km - 3) / 4);
    if (ext <= 0)
        return;
    Stream rng{uint64_t(seed ^ CRACK_SEED ^ 0x63616E79u) * 0xD1B54A32D192ED03ull + 3};
    const double R = g.radius_km, W = pl.width_rad;
    const double depth = (2 + 5 * rift) * ext;
    Vec3 e1, e2;
    tangents(pl.c, e1, e2);
    double phi = 2 * M_PI * rng.uniform();
    const double r0 = 0.35 * W, length = W * (0.6 + 1.2 * rift);
    Fracture main;
    main.kind = Fracture::Kind::Graben;
    main.age_myr = 0.75 * life_myr;
    main.throw_km = 0.5;
    std::vector<double> half;   // the trough's half-width along it, km
    for (double r = r0; r <= r0 + length; r += PATH_STEP_RAD) {
        const double u = (r - r0) / length;
        main.path.push_back(toward(pl.c, azimuth(e1, e2, phi), r));
        half.push_back((12 + 108 * std::pow(std::sin(M_PI * std::min(u, 1.0)), 0.7)) * (0.85 + 0.3 * rng.uniform()));
        phi += 0.25 * PATH_STEP_RAD / std::max(std::sin(r), 0.05) * rng.normal();
    }
    if (main.path.size() < 2)
        return;
    double mean_half = 0;
    for (double v : half)
        mean_half += v;
    main.width_km = 2 * mean_half / double(half.size());
    // Cut: a flat floor, steep walls, shallowing to nothing at its ends. Landslides
    // bite alcoves into either wall, each side its own.
    double bite[2][3];
    for (auto &side : bite)
        for (double &phase : side)
            phase = 2 * M_PI * rng.uniform();
    const double reach = 1.3 * 130 / R;
    for (std::size_t t = 0; t < g.dir.size(); t++) {
        double cut = 0;
        for (std::size_t k = 0; k < main.path.size(); k++) {
            const double d = angle(g.dir[t], main.path[k]);
            if (d > reach)
                continue;
            const double u = double(k) / double(main.path.size() - 1);
            const Vec3 &a = main.path[k], &b = main.path[std::min(k + 1, main.path.size() - 1)], &c = main.path[k ? k - 1 : 0];
            const Vec3 on{b.x - c.x, b.y - c.y, b.z - c.z}, across{a.y * on.z - a.z * on.y, a.z * on.x - a.x * on.z, a.x * on.y - a.y * on.x};
            const double *q = bite[g.dir[t].x * across.x + g.dir[t].y * across.y + g.dir[t].z * across.z > 0];
            const double s = double(k) * PATH_STEP_RAD * R;   // km along it
            const double x = d * R / half[k] * (1 + 0.13 * std::sin(s / 31 + q[0]) + 0.09 * std::sin(s / 17 + q[1]) + 0.06 * std::sin(s / 9 + q[2]));
            const double wall = smooth01((1.2 - x) / 0.5);
            cut = std::max(cut, depth * wall * std::pow(std::sin(M_PI * std::clamp(u, 0.0, 1.0)), 0.6));
        }
        h[t] = float(h[t] - cut);
    }
    out->push_back(main);
    // Side canyons: short grabens off its walls.
    const int sides = 2 + int(rng.uniform() * 4);
    for (int k = 0; k < sides; k++) {
        const std::size_t at = std::size_t(rng.uniform() * double(main.path.size() - 1));
        const Vec3 a = main.path[at], b = main.path[std::min(at + 1, main.path.size() - 1)];
        Vec3 along = unit({b.x - a.x, b.y - a.y, b.z - a.z});
        Vec3 side = {a.y * along.z - a.z * along.y, a.z * along.x - a.x * along.z, a.x * along.y - a.y * along.x};
        if (rng.uniform() < 0.5)
            side = {-side.x, -side.y, -side.z};
        Fracture f;
        f.kind = Fracture::Kind::Graben;
        f.width_km = std::clamp(0.3 * half[at], 8.0, 20.0);
        f.throw_km = 0.4 * depth;
        f.age_myr = main.age_myr * (0.9 + 0.1 * rng.uniform());
        const double len = (150 + 250 * rng.uniform()) / R;
        for (double r = half[at] / R; r <= half[at] / R + len; r += PATH_STEP_RAD)
            f.path.push_back(toward(a, side, r));
        if (f.path.size() >= 2)
            out->push_back(std::move(f));
    }
}

void contraction_scarps(const Grid &g, const RockState &state, double contraction_km, double radius_km, double te_km,
                        uint32_t seed, double life_myr, std::vector<Fracture> *out)
{
    if (contraction_km <= 0)
        return;
    constexpr double THROW_AT_MERCURY = 1.0, MERCURY_KM = 6.4, LENGTH_PER_THROW = 300, DIP_SHORTENING = 1.73;
    constexpr int SCARPS_MAX = 3000;
    Stream rng{uint64_t(seed ^ CRACK_SEED ^ 0x73636172u) * 0xA0761D6478BD642Full + 5};
    const double throw_km = THROW_AT_MERCURY * std::pow(contraction_km / MERCURY_KM, 0.4);
    const double length_km = LENGTH_PER_THROW * throw_km * std::sqrt(std::clamp(te_km / 120, 0.3, 3.0));
    // A great circle crosses a segment of angle l with chance l / pi: N
    // scarps of horizontal shortening 1.73 t take up 2 pi c along it.
    const double l = length_km / radius_km;
    const int count = std::min(SCARPS_MAX, int(std::lround(2 * M_PI * M_PI * contraction_km / (DIP_SHORTENING * throw_km * l))));
    auto nearest = [&](const Vec3 &v) {   // history.cpp's nearest_texel
        const FacePoint fp = cube_face_point(v);
        const int n = g.n, i = std::clamp(int((fp.a * 0.5 + 0.5) * n), 0, n - 1),
                  j = std::clamp(int((fp.b * 0.5 + 0.5) * n), 0, n - 1);
        return (std::size_t(fp.face) * std::size_t(n) + std::size_t(j)) * std::size_t(n) + std::size_t(i);
    };
    for (int k = 0; k < count; k++) {
        Fracture f;
        f.kind = Fracture::Kind::Thrust;
        f.throw_km = throw_km * (0.4 + 1.2 * rng.uniform());
        f.width_km = 3 * f.throw_km;   // the lobate front's breadth
        f.age_myr = life_myr * (0.05 + 0.85 * rng.uniform());
        const double len = length_km * (0.5 + rng.uniform()) / radius_km;
        const Vec3 c = rng.direction();
        Vec3 e1, e2;
        tangents(c, e1, e2);
        const Vec3 dir = azimuth(e1, e2, 2 * M_PI * rng.uniform());
        const double bend = (rng.uniform() - 0.5) * 2.0;   // arcuate: a radian of turn over its length at most
        std::vector<Vec3> path;
        Vec3 p = toward(c, dir, -len / 2), d = dir;
        // The direction at the start: from c's tangent back along the great circle.
        {
            const Vec3 q = toward(c, dir, -len / 2 + 1e-4);
            d = unit({q.x - p.x, q.y - p.y, q.z - p.z});
        }
        const int steps = std::max(2, int(len / PATH_STEP_RAD) + 1);
        const double step = len / (steps - 1), turn = bend / (steps - 1);
        for (int s = 0; s < steps; s++) {
            path.push_back(p);
            const Vec3 side{p.y * d.z - p.z * d.y, p.z * d.x - p.x * d.z, p.x * d.y - p.y * d.x};
            d = unit({d.x * std::cos(turn) + side.x * std::sin(turn), d.y * std::cos(turn) + side.y * std::sin(turn),
                      d.z * std::cos(turn) + side.z * std::sin(turn)});
            const Vec3 next = toward(p, d, step);
            const double back = dot(d, next);   // keep d tangent at the new point
            d = unit({d.x - back * next.x, d.y - back * next.y, d.z - back * next.z});
            p = next;
        }
        // Only on crust older than the scarp, all along it.
        bool old_enough = true;
        for (const Vec3 &v : path)
            old_enough = old_enough && HISTORY_SPAN_MYR - double(state.formed_myr[nearest(v)]) > f.age_myr;
        if (!old_enough)
            continue;
        f.path = std::move(path);
        out->push_back(std::move(f));
    }
}

void make_tessera(const Grid &g, std::vector<float> &h, RockState &state, double tessera, uint32_t seed,
                  double life_myr, std::vector<Fracture> *out)
{
    if (tessera <= 0)
        return;
    constexpr double LIFT_KM = 1.5, FOLD_SPACING_KM = 30, FOLD_LINE_KM = 250;
    constexpr int FOLDS_MAX = 6000;
    const std::size_t T = g.dir.size();
    // The highest share, by area.
    std::vector<uint32_t> order(T);
    for (uint32_t t = 0; t < T; t++)
        order[t] = t;
    std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) { return h[a] > h[b] || (h[a] == h[b] && a < b); });
    double world = 0;
    for (double a : g.area_km2)
        world += a;
    std::vector<float> mask(T, 0.0f);
    double taken = 0;
    for (uint32_t t : order) {
        if (taken >= tessera * world)
            break;
        mask[t] = 1;
        taken += g.area_km2[t];
    }
    // A soft edge one texel wide outside the mask.
    std::vector<float> soft = mask;
    for (std::size_t t = 0; t < T; t++)
        if (mask[t] == 0)
            for (int k = 0; k < 8; k++)
                if (mask[g.nb[t * 8 + std::size_t(k)]] > 0)
                    soft[t] = 0.4f;
    const float formed = float(HISTORY_SPAN_MYR - 2 * life_myr);
    for (std::size_t t = 0; t < T; t++) {
        h[t] = float(h[t] + LIFT_KM * soft[t]);
        if (mask[t] > 0) {
            state.rock[t] = uint8_t(Rock::Metamorphic);
            state.formed_myr[t] = std::min(state.formed_myr[t], formed);
        } else   // the rest remade at the overturn: its lava plains
            rework(state, t, Rock::Basalt, HISTORY_SPAN_MYR - life_myr);
    }
    // Two crossing fold sets, each line clipped to the tessera.
    Stream rng{uint64_t(seed ^ CRACK_SEED ^ 0x74657373u) * 0x9FB21C651E98DF25ull + 11};
    const double R = g.radius_km, total = 2 * taken / FOLD_SPACING_KM;
    const int lines = std::min(FOLDS_MAX, int(total / FOLD_LINE_KM));
    const double set_a = M_PI * rng.uniform();
    std::vector<uint32_t> inside;
    for (uint32_t t = 0; t < T; t++)
        if (mask[t] > 0)
            inside.push_back(t);
    if (inside.empty())
        return;
    for (int k = 0; k < lines; k++) {
        const Vec3 c = g.dir[inside[std::size_t(rng.uniform() * double(inside.size())) % inside.size()]];
        Vec3 north = {-c.x * c.y, 1 - c.y * c.y, -c.z * c.y};
        if (dot(north, north) < 1e-6)
            north = {1, 0, 0};
        north = unit(north);
        const Vec3 east{north.y * c.z - north.z * c.y, north.z * c.x - north.x * c.z, north.x * c.y - north.y * c.x};
        const double phi = set_a + (k % 2 ? M_PI / 2 + 0.35 * (rng.uniform() - 0.5) : 0) + 0.15 * rng.normal();
        const Vec3 dir = azimuth(north, east, phi);
        Fracture f;
        f.kind = Fracture::Kind::Fold;
        f.width_km = 8;
        f.throw_km = 0.3 + 0.3 * rng.uniform();
        f.age_myr = 2 * life_myr * (0.9 + 0.1 * rng.uniform());
        const double half = FOLD_LINE_KM * (0.5 + rng.uniform()) / 2 / R;
        for (double r = -half; r <= half; r += PATH_STEP_RAD) {
            const Vec3 p = toward(c, dir, r);
            const FacePoint fp = cube_face_point(p);
            const int n = g.n, i = std::clamp(int((fp.a * 0.5 + 0.5) * n), 0, n - 1),
                      j = std::clamp(int((fp.b * 0.5 + 0.5) * n), 0, n - 1);
            if (mask[(std::size_t(fp.face) * std::size_t(n) + std::size_t(j)) * std::size_t(n) + std::size_t(i)] <= 0) {
                if (f.path.size() >= 2)
                    out->push_back(f);
                f.path.clear();
                continue;
            }
            f.path.push_back(p);
        }
        if (f.path.size() >= 2)
            out->push_back(std::move(f));
    }
}

}   // namespace ecumene::rock
