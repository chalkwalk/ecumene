#include "rock/stamps.hpp"

#include <algorithm>
#include <array>
#include <cmath>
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

void trench(Fields &f, const Vec3 &c, double a, double depth)
{
    stamp(f, c, a, [&](std::size_t t, double x) {
        double w = smooth01((1.25 - x) / 0.5);
        f.height[t] = float(f.height[t] - depth * w);
        f.marks[t * 4 + 2] = float(std::max(double(f.marks[t * 4 + 2]), 0.7 * w));
    });
}

}   // namespace

// Young cones on a bulge, in a line as tall ones grow over a moving plume.
// They bury the craters under them, and end in a scarp, so they read as shapes.
std::vector<Top> shields(Fields &f, int count, StampRandom &rng, double *lon_deg)
{
    std::vector<Top> tops;
    if (count <= 0)
        return tops;
    const int n = f.n;
    *lon_deg = uniform(rng, -180, 180);
    double lon = *lon_deg * PI / 180;
    Vec3 centre = normalized({std::sin(lon), 0.1, std::cos(lon)});
    for (int fc = 0, t = 0; fc < 6; fc++)
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++, t++) {
                double x = angle_between(cube_texel_direction(fc, i, j, n), centre) / 0.7;
                f.height[std::size_t(t)] = float(f.height[std::size_t(t)] + 5 * std::exp(-x * x));
            }
    std::vector<float> calm = box_faces(f.height, n, std::max(5, n / 40) | 1);
    Vec3 line = random_direction(rng);
    line = normalized(add(line, scale(centre, -dot(line, centre))));
    for (int k = 0; k < count; k++) {
        Vec3 jitter{gauss(rng, 0, 0.05), gauss(rng, 0, 0.05), gauss(rng, 0, 0.05)};
        Vec3 c = normalized(add(add(centre, scale(line, 0.28 * (k - (count - 1) / 2.0))), jitter));
        double a = uniform(rng, 0.05, 0.11), peak = uniform(rng, 8, 20);
        tops.push_back({c, a});
        stamp(f, c, a, [&](std::size_t t, double x) {
            double wild = x * (1 + 0.12 * wobble(f, t));
            double body = smooth01((1.05 - wild) / 0.25);
            double h = peak * (0.25 * body + 0.75 * body * std::pow(std::max(1 - wild, 0.0), 0.8));
            h -= peak * 0.12 * smooth01((0.14 - wild) / 0.05);
            double skirt = smooth01((1.5 - wild) / 0.6);
            double old = f.height[t] * (1 - skirt) + calm[t] * skirt;
            f.height[t] = float(old + h);
            f.marks[t * 4 + 2] = float(std::max(double(f.marks[t * 4 + 2]), 0.35 * skirt));
            f.marks[t * 4 + 1] = float(f.marks[t * 4 + 1] * (1 - skirt));
        });
    }
    return tops;
}

// A canyon system east of the shields, with side canyons.
void rift(Fields &f, double s, const double *shield_lon_deg, StampRandom &rng)
{
    if (s <= 0)
        return;
    double lon = (shield_lon_deg ? *shield_lon_deg : uniform(rng, -180, 180)) * PI / 180 + 0.35;
    double lat = uniform(rng, -0.25, -0.05);
    Vec3 p{std::cos(lat) * std::sin(lon), std::sin(lat), std::cos(lat) * std::cos(lon)};
    double heading = 0, length = 1.3 * s + 0.2, travelled = 0;
    const Vec3 up{0, 1, 0};
    while (travelled < length) {
        Vec3 east = normalized(cross(up, p)), north = cross(p, east);
        double t = travelled / length;
        double a = (0.012 + 0.03 * std::pow(std::sin(PI * t), 0.7)) * (1 + 0.3 * gauss(rng, 0, 0.4));
        trench(f, p, a, 6 * s / 8);   // stamped over each other, so it sums to 6 km or so
        heading = 0.9 * heading + gauss(rng, 0, 0.07);
        if (rng.uniform() < 0.12) {   // a side canyon
            Vec3 q = p;
            double turn = (rng.uniform() < 0.5 ? -1.5 : 1.5) + gauss(rng, 0, 0.3);
            int steps = 3 + int(rng.uniform() * 7);   // randint(3, 9)
            for (int k = 0; k < steps; k++) {
                Vec3 e = normalized(cross(up, q));
                q = normalized(add(q, scale(add(scale(e, std::cos(turn)), scale(cross(q, e), std::sin(turn))), 0.012)));
                trench(f, q, a * 0.45, 0.8);
            }
        }
        double step = std::max(0.008, 0.5 * a);
        p = normalized(add(p, scale(add(scale(east, std::cos(heading)), scale(north, std::sin(heading))), step)));
        travelled += step;
    }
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
