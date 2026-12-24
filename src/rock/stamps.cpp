#include "rock/stamps.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <queue>
#include <unordered_map>
#include <vector>

namespace ecumene::rock {

namespace {

constexpr double PI = 3.14159265358979323846;

Vec3 add(const Vec3 &a, const Vec3 &b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 sub(const Vec3 &a, const Vec3 &b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 scale(const Vec3 &a, double s) { return {a.x * s, a.y * s, a.z * s}; }
double dot(const Vec3 &a, const Vec3 &b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 cross(const Vec3 &a, const Vec3 &b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
Vec3 normalized(const Vec3 &v) { return scale(v, 1 / std::sqrt(dot(v, v))); }

double smooth01(double x)
{
    x = std::clamp(x, 0.0, 1.0);
    return x * x * (3 - 2 * x);
}

double angle_between(const Vec3 &a, const Vec3 &b)
{
    Vec3 d{a.x - b.x, a.y - b.y, a.z - b.z};
    return 2 * std::asin(std::min(1.0, 0.5 * std::sqrt(dot(d, d))));
}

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

// shaders/rock_cap.glsl's cap_box.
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

// apply(texel, x) for every texel within reach of c, x the angle in units of a
// (World.stamp; reach 2.5 a unless given).
template <class F> void stamp(const Fields &fl, const Vec3 &c, double a, F apply, double reach = 0)
{
    if (reach <= 0)
        reach = 2.5 * a;
    const int n = fl.n;
    for (int f = 0; f < 6; f++) {
        std::array<int, 4> b = cap_box(f, c, reach, n);
        for (int j = b[1]; j < b[3]; j++)
            for (int i = b[0]; i < b[2]; i++) {
                double ang = angle_between(cube_texel_direction(f, i, j, n), c);
                if (ang < reach)
                    apply((std::size_t(f) * std::size_t(n) + std::size_t(j)) * std::size_t(n) + std::size_t(i), ang / a);
            }
    }
}

std::size_t texel_of(const Vec3 &d, int n)
{
    FacePoint p = cube_face_point(d);
    int i = std::clamp(int((p.a * 0.5 + 0.5) * n), 0, n - 1), j = std::clamp(int((p.b * 0.5 + 0.5) * n), 0, n - 1);
    return (std::size_t(p.face) * std::size_t(n) + std::size_t(j)) * std::size_t(n) + std::size_t(i);
}

Vec3 random_direction(StampRandom &rng)
{
    double x = rng.normal(), y = rng.normal(), z = rng.normal();
    return normalized({x, y, z});
}

double gauss(StampRandom &rng, double mu, double sigma) { return mu + sigma * rng.normal(); }
double uniform(StampRandom &rng, double a, double b) { return a + (b - a) * rng.uniform(); }

float &wobble(Fields &f, std::size_t t) { return f.more[t * 4 + 3]; }

}   // namespace

// The history's fractures, drawn at the bake's size (lid worlds): each one's
// largest offset along its path, so its own segments do not pile up.
void draw_fractures(Fields &f, double radius_km, const std::vector<Fracture> &fr,
                    const std::vector<float> &surface_myr, double degrade)
{
    const int n = f.n;
    const double texel_km = radius_km * PI / 2 / n;
    std::vector<float> acc(f.height.size(), 0.0f);
    std::vector<std::size_t> touched;
    // Gardening, as the bake's craters (Fassett & Thomson 2014), the fracture's
    // width standing for a crater's diameter.
    constexpr double GARDEN_KM2_MYR = 5.5e-6, GARDEN_FULL = 0.01, DEGRADE_MOON_KNOB = 0.6;
    for (const Fracture &fc : fr) {
        if (fc.path.size() < 2 || fc.width_km <= 0 || fc.throw_km <= 0)
            continue;
        // At least a little over a texel across, the throw lowered to keep its volume.
        const double half = std::max(0.5 * fc.width_km, 0.6 * texel_km);
        const double worn = degrade / DEGRADE_MOON_KNOB * GARDEN_KM2_MYR * fc.age_myr /
                            (GARDEN_FULL * fc.width_km * fc.width_km);
        const double amp = fc.throw_km * (0.5 * fc.width_km / half) * std::exp(-worn);
        if (amp < 1e-5)
            continue;
        const Fracture::Kind kind = fc.kind;
        const double back = kind == Fracture::Kind::Thrust ? 3.0 : 1.0;   // a thrust's gentle back slope, in half-widths
        const double a = half / radius_km, reach = (back + 0.2) * a;
        const double step = std::min(0.5 * texel_km, half) / radius_km;
        for (std::size_t k = 0; k + 1 < fc.path.size(); k++) {
            const Vec3 p0 = fc.path[k], p1 = fc.path[k + 1];
            const double seg = angle_between(p0, p1);
            const int m = std::max(1, int(std::ceil(seg / step)));
            Vec3 along = sub(p1, p0);
            for (int q = 0; q < m + (k + 2 == fc.path.size()); q++) {
                const Vec3 c = normalized(add(p0, scale(along, double(q) / m)));
                Vec3 tangent = sub(along, scale(c, dot(along, c)));
                const double tl = std::sqrt(dot(tangent, tangent));
                if (tl <= 0)
                    continue;
                const Vec3 side = cross(c, scale(tangent, 1 / tl));   // the hanging wall's side
                for (int fa = 0; fa < 6; fa++) {
                    std::array<int, 4> b = cap_box(fa, c, reach, n);
                    for (int j = b[1]; j < b[3]; j++)
                        for (int i = b[0]; i < b[2]; i++) {
                            const Vec3 d = cube_texel_direction(fa, i, j, n);
                            const double ang = angle_between(d, c);
                            if (ang >= reach)
                                continue;
                            const std::size_t t = (std::size_t(fa) * std::size_t(n) + std::size_t(j)) * std::size_t(n) + std::size_t(i);
                            if (double(surface_myr[t]) < fc.age_myr)
                                continue;   // younger ground: laid over it
                            const double x = ang / a;
                            double v;
                            if (kind == Fracture::Kind::Graben)   // a flat floor between two walls
                                v = smooth01((1 - x) / 0.3);
                            else if (kind == Fracture::Kind::Fold)   // a low ridge
                                v = smooth01(1 - x);
                            else {   // a lobate step: steep front, gentle back
                                const double u = dot(d, side) >= 0 ? x : -x;
                                v = u < 0 ? smooth01(1 + u / 0.3) : 1 - smooth01(u / back);
                            }
                            v *= amp;
                            if (v <= acc[t])
                                continue;
                            if (acc[t] == 0)
                                touched.push_back(t);
                            acc[t] = float(v);
                        }
                }
            }
        }
        const double sign = kind == Fracture::Kind::Graben ? -1 : 1;
        for (std::size_t t : touched) {
            f.height[t] = float(f.height[t] + sign * acc[t]);
            acc[t] = 0;
        }
        touched.clear();
    }
}

std::vector<float> lava_flows(std::vector<float> height, const std::vector<float> &rough, int n, double radius_km,
                              const std::vector<Vent> &vents, int count, double span_myr, double typical_km2,
                              StampRandom &rng)
{
    std::vector<float> youngest(height.size(), NO_FLOW);
    if (vents.empty())
        return youngest;
    // The ground a flow spreads over rather than runs down: ~1 m a km (long
    // basalt flows lie on 0.1 to 1 m a km).
    constexpr double SPREAD_SLOPE = 0.001;
    constexpr float THICK_KM = 0.06;   // a flow field's thickness: the next one goes round it
    std::vector<double> ages;
    for (int k = 0; k < count; k++)
        ages.push_back(span_myr * rng.uniform());
    std::sort(ages.begin(), ages.end(), std::greater<>());   // the oldest first
    std::vector<int> taken(height.size(), -1);
    using Entry = std::pair<double, uint32_t>;
    for (int k = 0; k < count; k++) {
        const Vent &v = vents[std::size_t(rng.uniform() * double(vents.size()) * 0.999999)];
        const double age = ages[std::size_t(k)];
        const double km2 = std::min(typical_km2 * std::exp(0.9 * rng.normal()), 0.02 * 4 * PI * radius_km * radius_km);
        // From somewhere on the volcano's flanks or the plains just round it.
        Vec3 off = random_direction(rng);
        off = sub(off, scale(v.c, dot(off, v.c)));
        const double r = v.radius_rad * (0.2 + 1.3 * rng.uniform());
        const Vec3 source = normalized(add(v.c, scale(off, r / std::sqrt(std::max(dot(off, off), 1e-12)))));
        std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> front;   // where it goes next: the lowest
        auto push = [&](std::size_t t, const Vec3 &d) {
            if (taken[t] == k)
                return;
            taken[t] = k;
            front.push({double(height[t]) + rough[t] + SPREAD_SLOPE * radius_km * angle_between(d, source), uint32_t(t)});
        };
        push(texel_of(source, n), source);
        double covered = 0;
        while (!front.empty() && covered < km2) {
            const uint32_t t = front.top().second;
            front.pop();
            youngest[t] = float(age);
            height[t] += THICK_KM;
            const int f = int(t / uint32_t(n * n)), j = int(t / uint32_t(n)) % n, i = int(t % uint32_t(n));
            covered += cube_texel_solid_angle(i, j, n) * radius_km * radius_km;
            for (int q = 0; q < 9; q++)   // the diagonals too, or its channels follow the grid
                if (q != 4) {
                    const Vec3 d = cube_texel_direction(f, i + q % 3 - 1, j + q / 3 - 1, n);
                    push(texel_of(d, n), d);
                }
        }
    }
    return youngest;
}

float flow_at(const std::vector<float> &age, int n, const Vec3 &dir)
{
    // The four cells round it vote, each by its bilinear weight.
    const FacePoint p = cube_face_point(dir);
    const double x = std::clamp((p.a * 0.5 + 0.5) * n - 0.5, 0.0, n - 1.0), y = std::clamp((p.b * 0.5 + 0.5) * n - 0.5, 0.0, n - 1.0);
    const int i = std::min(int(x), n - 2), j = std::min(int(y), n - 2);
    const double u = x - i, v = y - j, weight[4] = {(1 - u) * (1 - v), u * (1 - v), (1 - u) * v, u * v};
    float cell[4];
    for (int k = 0; k < 4; k++)
        cell[k] = age[(std::size_t(p.face) * std::size_t(n) + std::size_t(j + k / 2)) * std::size_t(n) + std::size_t(i + k % 2)];
    float best = NO_FLOW;
    double most = -1;
    for (int k = 0; k < 4; k++) {
        double votes = 0;
        for (int q = 0; q < 4; q++)
            votes += cell[q] == cell[k] ? weight[q] : 0;
        if (votes > most)
            most = votes, best = cell[k];
    }
    return best;
}

// Water that once ran downhill, cutting as it went, where it has not been buried.
void valleys(Fields &f, double s, StampRandom &rng)
{
    if (s <= 0)
        return;
    const int n = f.n;
    double pixel = PI / 2 / n, a = std::max(1.2 * pixel, 0.002);
    const Vec3 tilt{0.3, 0.9, 0.31};
    auto h_at = [&](const Vec3 &q) { return double(f.height[texel_of(q, n)]); };
    int rivers = int(500 * s), steps = int(60 / std::max(a / 0.002, 1.0)) + 20;
    for (int r = 0; r < rivers; r++) {
        Vec3 p = random_direction(rng);
        if (f.more[texel_of(p, n) * 4 + 2] > 0.3 || std::abs(p.y) > 0.75)
            continue;
        for (int k = 0; k < steps; k++) {
            Vec3 e = normalized(cross(p, tilt)), nn = cross(p, e);
            double best = 1e9;
            Vec3 chosen = p;
            for (int i = 0; i < 8; i++) {
                double t = i * PI / 4;
                Vec3 q = normalized(add(p, scale(add(scale(e, std::cos(t)), scale(nn, std::sin(t))), 2.5 * a)));
                double h = h_at(q) + gauss(rng, 0, 0.04);
                if (h < best)
                    best = h, chosen = q;
            }
            if (h_at(p) < best - 0.05 && k > 8)
                break;
            p = chosen;
            stamp(f, p, a, [&](std::size_t t, double x) { f.height[t] = float(f.height[t] - 0.06 * smooth01(1.2 - x)); });
        }
    }
}

// Dark volcanic calderas (Io paterae): steep-walled sunken floors flanked by
// raised volcanic rims; some ringed by mottled red pyroclastic plume fall.
void calderas(Fields &f, int count, StampRandom &rng)
{
    for (int k = 0; k < count; k++) {
        Vec3 c = random_direction(rng);
        double a = 0.005 * std::exp(uniform(rng, 0, 1.9));
        double depth = uniform(rng, 1.4, 2.8);
        stamp(
            f, c, a,
            [&](std::size_t t, double x) {
                double wb = wobble(f, t);
                double xr = x * (1.0 + 0.45 * wb);
                double floor_w = smooth01((1.0 - xr) / 0.25);
                // The rim, faded out before the stamp's reach: where the wobble
                // stretches the caldera it would otherwise stop there in a step.
                double rim = std::exp(-std::pow((xr - 1.05) / 0.28, 2.0)) * smooth01((2.4 - x) / 0.8);
                f.height[t] = float(f.height[t] - depth * floor_w + 0.34 * depth * rim);
                f.marks[t * 4 + 3] = float(std::max(double(f.marks[t * 4 + 3]), floor_w));
            },
            2.4 * a);
        if (rng.uniform() < 0.10) {
            double r = uniform(rng, 0.08, 0.22), width = r * uniform(rng, 0.18, 0.42);
            stamp(
                f, c, a,
                [&](std::size_t t, double x) {
                    double wb = wobble(f, t);
                    double y = x * a * (1.0 + 0.18 * wb);
                    double v = std::exp(-((y - r) / width) * ((y - r) / width)) * std::clamp(0.75 + 0.45 * wb, 0.25, 1.0);
                    f.more[t * 4] = float(std::max(double(f.more[t * 4]), v));
                },
                1.6 * r);
        }
    }
}

// Double-ridged tectonic fissures on an ice shell, as the tides crack and pump
// it: a sunken central medial trough flanked by raised double ridges, some in
// scalloped cycloids, newest on top and darkest.
void lineae(Fields &f, int count, StampRandom &rng)
{
    const double pixel = PI / 2 / f.n;
    const Vec3 tilt{0.3, 0.9, 0.31};
    for (int i = 0; i < count; i++) {
        Vec3 p = random_direction(rng);
        double heading = uniform(rng, 0, 6.28);
        bool scallop = rng.uniform() < 0.3;
        bool major = rng.uniform() < 0.30;   // wider pull-apart fissure vs finer crack
        double a = std::max(1.5 * pixel, (major ? 0.0032 : 0.0020) * std::exp(uniform(rng, 0, 1.1)));
        double faint = 0.25 + 0.75 * i / std::max(1, count - 1);
        double relief = (major ? 0.42 : 0.22) * faint;
        double length = uniform(rng, 0.2, 1.8);
        double step = 0.75 * a, done = 0, arc = 0;
        // The track first (the same walk as before), then the profile from each
        // texel's distance to it, once per lineament: across the track, not
        // round each step, so the steps don't pile up or fill the trough.
        std::vector<Vec3> track{p};
        while (done < length) {
            Vec3 e = normalized(cross(p, tilt)), nn = cross(p, e);
            if (scallop) {
                arc += step;
                if (arc > 0.13)
                    arc = 0, heading -= 1.2;
                heading += 2.4 * step / 0.13 * 0.5;
            } else {
                heading += gauss(rng, 0, 0.012);
            }
            p = normalized(add(p, scale(add(scale(e, std::cos(heading)), scale(nn, std::sin(heading))), step)));
            track.push_back(p);
            done += step;
        }
        // x, the distance across the track in units of w = 1.35 a: the central
        // fissure (x < 0.38) drops below the shell, the flanking double ridges
        // peak near x ~ 0.62, the stain fades out by x = 1.
        const double w = 1.35 * a, reach = 1.6 * w;
        std::unordered_map<std::size_t, double> across;
        const std::size_t face_px = std::size_t(f.n) * std::size_t(f.n);
        for (std::size_t s = 0; s + 1 < track.size(); s++) {
            const Vec3 p0 = track[s], p1 = track[s + 1], seg = sub(p1, p0);
            const double len2 = std::max(dot(seg, seg), 1e-30);
            stamp(
                f, normalized(add(p0, p1)), w,
                [&](std::size_t t, double) {
                    const int face = int(t / face_px);
                    const std::size_t r = t % face_px;
                    const Vec3 d = cube_texel_direction(face, int(r % std::size_t(f.n)), int(r / std::size_t(f.n)), f.n);
                    const double u = std::clamp(dot(sub(d, p0), seg) / len2, 0.0, 1.0);
                    const Vec3 q = sub(d, add(p0, scale(seg, u)));
                    const double x = std::sqrt(dot(q, q)) / w;
                    auto it = across.find(t);
                    if (it == across.end())
                        across.emplace(t, x);
                    else
                        it->second = std::min(it->second, x);
                },
                reach + 0.5 * std::sqrt(len2));
        }
        for (const auto &[t, x] : across) {
            if (x >= 1.6)
                continue;
            const double trough = std::exp(-std::pow(x / 0.28, 2.0));
            const double ridge = std::exp(-std::pow((x - 0.62) / 0.22, 2.0));
            const double stain = smooth01((1.0 - x) / 0.55) * (0.45 + 0.55 * trough) * faint;
            f.more[t * 4 + 1] = float(std::max(double(f.more[t * 4 + 1]), stain));
            f.height[t] = float(f.height[t] + relief * (0.55 * ridge - 1.0 * trough));
        }
    }
}

}   // namespace ecumene::rock
