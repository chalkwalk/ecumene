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
                // A canyon narrows to its ends, as the cracks that opened it died out.
                const double u01 = (double(k) + double(q) / m) / double(fc.path.size() - 1);
                const double taper = kind == Fracture::Kind::Graben && fc.width_km > 40
                                         ? 0.1 + 0.9 * std::pow(std::max(std::sin(PI * std::min(u01, 1.0)), 0.0), 0.7)
                                         : 1.0;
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
                            const double x = ang / (a * taper);
                            double v;
                            if (kind == Fracture::Kind::Graben)   // a flat floor between two walls
                                v = smooth01((1 - x) / 0.3);
                            else if (kind == Fracture::Kind::Fold)   // a low ridge
                                v = smooth01(1 - x);
                            else {   // a lobate step: steep front, gentle back
                                const double u = dot(d, side) >= 0 ? x : -x;
                                v = u < 0 ? smooth01(1 + u / 0.3) : 1 - smooth01(u / back);
                            }
                            v *= amp * std::min(1.0, 1.5 * taper);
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

std::vector<Vent> fissure_vents(const std::vector<float> &height, int n, const std::vector<Vent> &volcanoes, int count,
                                double anywhere, StampRandom &rng)
{
    constexpr double PROVINCE_RAD = 0.3;   // a plume head's spread, ~1000 to 2000 km across (Tharsis, Deccan)
    std::vector<float> sorted;
    for (std::size_t t = 0; t < height.size(); t += 7)
        sorted.push_back(height[t]);
    std::sort(sorted.begin(), sorted.end());
    const double middle = sorted[sorted.size() / 2], depth = std::max(middle - sorted[sorted.size() / 10], 0.2);   // km; level ground has no lows
    double most = 1e-9;
    for (const Vent &v : volcanoes)
        most = std::max(most, v.activity);
    std::vector<Vent> out;
    while (int(out.size()) < count) {
        Vent v;
        v.radius_rad = 0.03;
        v.activity = std::exp(1.3 * (1 - anywhere) * rng.normal());   // a few build whole fields, most erupt once or twice; through a thin lid, all alike
        bool opened = false;
        for (int tries = 0; tries < 200 && !opened; tries++) {
            v.c = random_direction(rng);
            double near = 0;
            for (const Vent &o : volcanoes) {
                const double r = angle_between(v.c, o.c) / PROVINCE_RAD;
                near = std::max(near, std::sqrt(o.activity / most) * std::exp(-r * r));
            }
            const double thin = std::clamp((middle - height[texel_of(v.c, n)]) / depth, 0.0, 1.0);
            const double likely = std::max({near, 0.4 * thin * thin, 0.02});
            opened = rng.uniform() < likely + (1 - likely) * anywhere;
        }
        out.push_back(v);
    }
    return out;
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
    constexpr float THICK_KM = 0.06f;   // a flow field's thickness: the next one goes round it
    constexpr int FINGERS = 7;              // about as many to an eruption (ours)
    constexpr double LONG_BY_WIDE = 22;      // a finger's length over its width (long basalt flows: ~5 to 50)
    const double cell_km = PI / 2 / n * radius_km;
    std::vector<double> ages;
    for (int k = 0; k < count; k++)
        ages.push_back(span_myr * rng.uniform());
    std::sort(ages.begin(), ages.end(), std::greater<>());   // the oldest first
    std::vector<int> taken(height.size(), -1);
    std::vector<int> queued(height.size(), 0);
    int ponds = 0;
    std::vector<double> upto;   // the vents' activity, summed
    for (const Vent &v : vents)
        upto.push_back((upto.empty() ? 0.0 : upto.back()) + v.activity);
    for (int k = 0; k < count; k++) {
        const auto pick = std::upper_bound(upto.begin(), upto.end(), rng.uniform() * upto.back() * 0.999999);
        const Vent &v = vents[std::size_t(pick - upto.begin())];
        const double age = ages[std::size_t(k)];
        const double km2 = std::min(typical_km2 * std::exp(0.9 * rng.normal()), 0.02 * 4 * PI * radius_km * radius_km);
        // From its summit and the rifts down its flanks, a finger at a time:
        // each runs downhill, holding its heading where the ground is level,
        // forks, and stops when its lava is spent. One that meets rising
        // ground ponds there. A later finger lies over those before it.
        double covered = 0;
        std::vector<uint32_t> touched;
        auto lay = [&](std::size_t t, float when) {
            youngest[t] = when;
            if (taken[t] == k)
                return;
            taken[t] = k;
            touched.push_back(uint32_t(t));
            const int j = int(t / std::size_t(n)) % n, i = int(t % std::size_t(n));
            covered += cube_texel_solid_angle(i, j, n) * radius_km * radius_km;
        };
        struct Finger {
            Vec3 at, heading;   // heading: along the ground there
            double length, width;   // km
        };
        auto level = [&](const Vec3 &d) { return double(height[texel_of(d, n)]); };   // not its unevenness: a flow tens of m thick drowns that
        auto along = [](const Vec3 &q, const Vec3 &h) { return normalized(sub(h, scale(q, dot(h, q)))); };
        // Lava with nowhere to run spreads, lowest ground first, till it covers `full` km2.
        auto pond = [&](const Vec3 &from, double full, float when) {
            using Entry = std::pair<double, uint32_t>;
            std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> front;
            ponds++;
            auto push = [&](std::size_t t, const Vec3 &d) {
                if (queued[t] == ponds)
                    return;
                queued[t] = ponds;
                front.push({double(height[t]) + rough[t] + SPREAD_SLOPE * radius_km * angle_between(d, from), uint32_t(t)});
            };
            push(texel_of(from, n), from);
            while (!front.empty() && covered < full) {
                const uint32_t t = front.top().second;
                front.pop();
                lay(t, when);
                const int f = int(t / uint32_t(n * n)), j = int(t / uint32_t(n)) % n, i = int(t % uint32_t(n));
                for (int q = 0; q < 9; q++)   // the diagonals too, or its channels follow the grid
                    if (q != 4) {
                        const Vec3 d = cube_texel_direction(f, i + q % 3 - 1, j + q / 3 - 1, n);
                        push(texel_of(d, n), d);
                    }
            }
        };
        const double lobe_km2 = km2 / FINGERS, wide = std::max(std::sqrt(lobe_km2 / LONG_BY_WIDE), 1.1 * cell_km);
        const double first_turn = 2 * PI * rng.uniform();
        std::vector<Finger> forks;
        Vec3 end = v.c;
        for (int lobe = 0; lobe < 4 * FINGERS && covered < km2; lobe++) {
            Finger g;
            if (!forks.empty()) {
                g = forks.back();
                forks.pop_back();
            } else {
                const Vec3 e = along(v.c, std::abs(v.c.y) < 0.9 ? Vec3{0, 1, 0} : Vec3{1, 0, 0}), nn = cross(v.c, e);
                const double turn = first_turn + 2.4 * lobe + 0.3 * rng.normal();   // the golden angle: all round, in no order
                g.heading = add(scale(e, std::cos(turn)), scale(nn, std::sin(turn)));
                g.at = normalized(add(v.c, scale(g.heading, 0.6 * v.radius_rad * rng.uniform())));
                g.width = wide * std::exp(0.3 * rng.normal());
                g.length = lobe_km2 / wide * std::exp(0.35 * rng.normal());
            }
            const float when = float(age * (1 - 0.002 * lobe));
            const double step = std::max(0.4 * g.width, 0.8 * cell_km), look = std::max(0.5 * g.width, cell_km) / radius_km;
            const double fork_at = rng.uniform() < 0.5 ? g.length * (0.25 + 0.5 * rng.uniform()) : 1e9;
            double lowest = level(g.at), swell = 0, sway = 0;
            bool forked = false;
            for (double gone = 0; gone < g.length && covered < km2; gone += step) {
                g.heading = along(g.at, g.heading);
                const Vec3 side = cross(g.at, g.heading);
                // Its width: widest a third of the way, then thinning to a toe as its lava is spent.
                const double u = gone / g.length;
                swell = 0.85 * swell + 0.1 * rng.normal();
                const double half = 0.5 * g.width * (0.5 + 0.5 * smooth01(u / 0.3)) * (1 - 0.65 * u) * std::exp(swell);
                const int reach = std::max(1, int(half / (0.7 * cell_km)));   // never a lone cell: that would draw as a square
                for (int a = -reach; a <= reach; a++)
                    for (int b = -reach; b <= reach; b++)
                        if (a * a + b * b <= reach * reach) {
                            const double s = 0.7 * cell_km / radius_km;
                            lay(texel_of(normalized(add(g.at, add(scale(g.heading, a * s), scale(side, b * s)))), n), when);
                        }
                // Down the slope, as steeply as it falls, else on as it was going.
                const double ahead = (level(normalized(add(g.at, scale(g.heading, look)))) - level(normalized(add(g.at, scale(g.heading, -look))))) / (2 * look * radius_km);
                const double across = (level(normalized(add(g.at, scale(side, look)))) - level(normalized(add(g.at, scale(side, -look))))) / (2 * look * radius_km);
                const double pull = 1.1 / (std::hypot(ahead, across) + SPREAD_SLOPE);
                sway = 0.7 * sway + 0.07 * rng.normal();
                g.heading = normalized(add(scale(g.heading, 1 - pull * ahead), scale(side, sway - pull * across)));
                if (!forked && gone > fork_at) {
                    forked = true;
                    const double way = (rng.uniform() < 0.5 ? -1 : 1) * (0.5 + 0.4 * rng.uniform());
                    forks.push_back({g.at, add(scale(g.heading, std::cos(way)), scale(cross(g.at, g.heading), std::sin(way))),
                                     0.7 * (g.length - gone), 0.75 * g.width});
                }
                g.at = normalized(add(g.at, scale(g.heading, step / radius_km)));
                const double here = level(g.at);
                if (here > lowest + 2 * THICK_KM) {   // it can't climb: the rest of it ponds, lowest ground first
                    const Vec3 back = normalized(sub(g.at, scale(g.heading, step / radius_km)));
                    pond(back, std::min(km2, covered + 1.5 * g.width * g.width), when);
                    break;
                }
                lowest = std::min(lowest, here);
            }
            end = g.at;
        }
        if (covered < km2)   // crowded vents: what its fingers could not carry spreads from the last one's end
            pond(end, km2, float(age * (1 - 0.002 * 4 * FINGERS)));
        for (uint32_t t : touched)
            height[t] += THICK_KM;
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

FlowPart flow_part(const std::vector<float> &age, int n, const Vec3 &dir, double radius_km, double fine_km)
{
    constexpr double CRISP_KM = 4, SHEET_KM = 24;   // the margins' widths (ours)
    constexpr int RINGS = 4, SPOKES = 8;
    const double cell = PI / 2 / n, most = std::min(0.5 * SHEET_KM / radius_km, 2.5 * cell);
    const Vec3 e = normalized(cross(std::abs(dir.y) < 0.9 ? Vec3{0, 1, 0} : Vec3{1, 0, 0}, dir)), nn = cross(dir, e);
    auto at = [&](double r, int s, int ring) {
        const double turn = 2 * PI * (s + 0.5 * (ring & 1)) / SPOKES;
        return flow_at(age, n, normalized(add(dir, add(scale(e, r * std::cos(turn)), scale(nn, r * std::sin(turn))))));
    };
    auto reach = [&](float a) {   // half its margin's width, radians
        const double u = std::fmod(double(a) * 3571.0, 1.0);
        return std::clamp(0.5 * CRISP_KM * std::pow(SHEET_KM / CRISP_KM, u) / radius_km, 0.5 * fine_km / radius_km, most);
    };
    FlowPart p;
    const float here = flow_at(age, n, dir);
    float youngest = here;
    bool alone = true;
    for (int ring = 1; ring <= RINGS; ring++)
        for (int s = 0; s < SPOKES; s++) {
            const double r = most * ring / RINGS;
            const float a = at(r, s, ring);
            alone = alone && a == here;
            if (a < youngest && r <= reach(a))
                youngest = a;
        }
    if (alone || youngest >= NO_FLOW) {
        p.covered = here < NO_FLOW ? 1.0f : 0.0f, p.age = here;
        return p;
    }
    // Its share of a disc as wide as its margin, equal areas to a sample.
    const double wide = reach(youngest);
    int in = here == youngest, all = 1;
    if (here != youngest)
        p.others = here;
    for (int ring = 0; ring < RINGS; ring++)
        for (int s = 0; s < SPOKES; s++, all++) {
            const float a = at(wide * std::sqrt((ring + 0.5) / RINGS), s, ring);
            in += a == youngest;
            if (a != youngest && a < p.others)
                p.others = a;
        }
    p.covered = float(in) / float(all), p.age = youngest;
    return p;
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

// Volcanic calderas (Io's paterae): sunken floors with raised rims. A few hold
// fresh lava, black and sharp; most have crusted over, olive, or yellow under
// sulfur, some on one side alone. Round some lies what they threw out: dark
// ash close in, a ring of red sulfur, or a sheet of white frost.
std::vector<Vent> calderas(Fields &f, int count, StampRandom &rng)
{
    std::vector<Vent> all;
    for (int k = 0; k < count; k++) {
        const Vec3 c = random_direction(rng);
        const double a = std::clamp(0.012 * std::exp(0.5 * rng.normal()), 0.004, 0.04);   // Io's: 41 km across on average (Radebaugh et al. 2001)
        const double depth = uniform(rng, 1.4, 2.8), kind = rng.uniform(), tone = rng.uniform();
        const double dark = kind < 0.12 ? 0.9 + 0.1 * tone : kind < 0.6 ? 0.45 + 0.25 * tone : 0.2 + 0.2 * tone;
        const double edge = kind < 0.12 ? 0.15 : uniform(rng, 0.15, 0.4);
        const double half = kind < 0.6 && rng.uniform() < 0.4 ? 1 : 0;   // crusted over on one side
        const Vec3 side = random_direction(rng);
        stamp(
            f, c, a,
            [&](std::size_t t, double x) {
                const double wb = wobble(f, t), xr = x * (1.0 + 0.45 * wb);
                const double floor_w = smooth01((1.0 - xr) / 0.25);
                // The rim, faded out before the stamp's reach: where the wobble
                // stretches the caldera it would otherwise stop there in a step.
                const double rim = std::exp(-std::pow((xr - 1.05) / 0.28, 2.0)) * smooth01((2.4 - x) / 0.8);
                f.height[t] = float(f.height[t] - depth * floor_w + 0.2 * depth * rim);
                const int fc = int(t / (std::size_t(f.n) * f.n)), i = int(t % f.n), j = int(t / f.n) % f.n;
                const double across = dot(sub(cube_texel_direction(fc, i, j, f.n), c), side) / a + 0.5 * wb;
                const double lit = dark * (1 - half * 0.6 * smooth01(across / 0.4 + 0.3));
                const double shade = lit * smooth01((1.0 - xr) / edge);
                f.marks[t * 4 + 3] = float(std::max(double(f.marks[t * 4 + 3]), shade));
            },
            2.4 * a);
        if (kind < 0.6 && rng.uniform() < 0.08) {
            // A plume: its ash falls thickest close in; its gas goes further, and
            // freezes as pale frost where the umbrella comes down, a ring of it.
            // How far goes by its gas, not its caldera: Io's rings lie 100 to 300 km out.
            const double r = 0.025 * std::exp(0.45 * rng.normal()), much = uniform(rng, 0.45, 1.0);
            const double lands = r * uniform(rng, 1.7, 2.3), width = 0.75 * r;
            stamp(
                f, c, a,
                [&](std::size_t t, double x) {
                    const double wb = wobble(f, t), y = x * a * (1.0 + 0.1 * wb);
                    f.marks[t * 4 + 2] = float(std::max(double(f.marks[t * 4 + 2]), much * std::exp(-(y / r) * (y / r))));
                    const double q = (y - lands) / width, frost = 0.85 * much * std::exp(-q * q) * std::clamp(0.8 + 0.4 * wb, 0.3, 1.0);
                    float &was = f.more[t * 4];
                    if (frost > std::abs(was))
                        was = float(-frost);
                },
                4.0 * r);
        }
        const double thrown = rng.uniform();
        // How often by what they cover of Io: red 0.086, white 0.069, dark 0.006 (Williams et al. 2011).
        if (thrown < 0.085) {
            const bool red = thrown < 0.055;
            const double r = red ? uniform(rng, 0.08, 0.22) : uniform(rng, 0.05, 0.16);
            const double width = r * (red ? uniform(rng, 0.18, 0.42) : uniform(rng, 0.5, 0.9)), much = uniform(rng, 0.35, 1.0);
            stamp(
                f, c, a,
                [&](std::size_t t, double x) {
                    const double wb = wobble(f, t), y = x * a * (1.0 + 0.18 * wb);
                    const double v = much * std::exp(-((y - r) / width) * ((y - r) / width)) * std::clamp(0.75 + 0.45 * wb, 0.25, 1.0);
                    float &was = f.more[t * 4];
                    if (v > std::abs(was))
                        was = float(red ? v : -v);
                },
                red ? 1.9 * r : 2.6 * r);
        }
        Vent v;
        v.c = c, v.radius_rad = a, v.activity = kind < 0.12 ? 3 : 1;
        all.push_back(v);
    }
    return all;
}

// Which way an ice shell cracks at p: along `along`, across its greatest
// tension (returned; below 0, none), as the shell slips round over the ocean
// by `slip` from where the tide's bulge first shaped it at longitude `from`
// (Leith & McKinnon 1996's thin shell, stretched along one axis: tension at
// the bulge, squeezed round the belt between; the change of axis is the stress).
static double tide_crack(const Vec3 &p, double from, double slip, Vec3 *along)
{
    const Vec3 e = normalized(cross(std::abs(p.y) < 0.9 ? Vec3{0, 1, 0} : Vec3{1, 0, 0}, p)), nn = cross(p, e);
    double ee = 0, en = 0, nn2 = 0;
    for (int k = 0; k < 2; k++) {
        const double lon = from + (k ? slip : 0.0), sign = k ? 1 : -1;
        const Vec3 axis{std::cos(lon), 0, -std::sin(lon)};
        const double c = dot(p, axis), cos2 = 2 * c * c - 1;
        const double out = 5 + 3 * cos2, round = -(1 - 9 * cos2);   // away from the bulge, and round it
        const double x = dot(axis, e), y = dot(axis, nn), r2 = std::max(x * x + y * y, 1e-12);
        ee += sign * (out * x * x + round * y * y) / r2;
        nn2 += sign * (out * y * y + round * x * x) / r2;
        en += sign * (out - round) * x * y / r2;
    }
    const double turn = 0.5 * std::atan2(2 * en, ee - nn2);   // the tension's direction
    *along = add(scale(e, -std::sin(turn)), scale(nn, std::cos(turn)));
    return 0.5 * (ee + nn2) + std::hypot(0.5 * (ee - nn2), en);
}

// An ice shell's cracks, as the tides open and pump them: `count` broad ones
// (BROAD_KM across and more) and the many finer behind each, as widths fall
// off by a power law. Each follows the tension of its own time, for the shell
// slips round over its ocean and the stress turns with it; some in scalloped
// cycloids, a day's arc at a time (Hoppa et al. 1999). A stain that fades with
// age, and on the broad ones a trough between double ridges. A crack finer
// than a texel is drawn as faint as its share of it.
double crack_open(double way, bool wedge)
{
    way = std::clamp(way, 0.0, 1.0);
    return wedge ? way * std::sqrt(std::min(1.0, 8 * (1 - way))) : 2 * std::sqrt(way * (1 - way));
}

void lineae(Fields &f, double radius_km, int count, StampRandom &rng)
{
    constexpr double BROAD_KM = 6.3, FINEST_KM = 1, WIDEST_KM = 18, FALL = 2.5;   // Europa's ridges ~1 km, its great bands ~20
    constexpr double LENGTHS = 110, LONGEST = 1.8;   // a crack's length in its widths; radians
    constexpr double SLIP = 0.5, CYCLOID_KM = 100;
    if (count <= 0)
        return;
    const double pixel = PI / 2 / f.n;
    const int all = int(count * std::pow(BROAD_KM / FINEST_KM, FALL));
    const std::size_t face_px = std::size_t(f.n) * std::size_t(f.n);
    std::unordered_map<std::size_t, std::pair<double, double>> across;   // the distance to the track, and the taper there
    for (int i = 0; i < all; i++) {   // oldest first
        const double age = 1 - double(i) / all;
        const double u = rng.uniform();
        const double km = std::min(WIDEST_KM, FINEST_KM * std::pow(std::max(u, 1e-9), -1 / FALL));
        const double length = std::min(LONGEST, LENGTHS * km / radius_km * std::exp(0.5 * rng.normal()));
        const double from = uniform(rng, 0, PI), off = 0.22 * rng.normal();   // local flaws turn it aside
        const bool scallop = rng.uniform() < 0.3 && km < 6;
        const double arc_len = CYCLOID_KM / radius_km * std::exp(0.3 * rng.normal()), bow = rng.uniform() < 0.5 ? 1 : -1;
        Vec3 p, h;
        double pull = 0;
        for (int k = 0; k < 20 && pull <= 0; k++)
            p = random_direction(rng), pull = tide_crack(p, from, SLIP, &h);
        double true_half = 0.5 * km / radius_km, half = std::max(true_half, 0.8 * pixel);
        const double step = std::max(0.02, 0.5 * half) < 0.5 * arc_len || !scallop ? std::max(0.02, 0.5 * half) : 0.25 * arc_len;
        if (rng.uniform() < 0.5)
            h = scale(h, -1);
        std::vector<Vec3> track{p};
        for (double done = 0; done < length; done += step) {
            Vec3 a;
            if (tide_crack(p, from, SLIP, &a) <= 0)
                break;   // squeezed shut: it stops
            if (dot(a, h) < 0)
                a = scale(a, -1);
            h = a;
            // The scallop: each arc opens turned one way and closes turned the other, then a cusp.
            const double bend = scallop ? bow * 0.9 * (2 * std::fmod(done, arc_len) / arc_len - 1) : 0;
            const Vec3 side = cross(p, a);
            p = normalized(add(p, add(scale(a, step * std::cos(off + bend)), scale(side, step * std::sin(off + bend)))));
            track.push_back(p);
        }
        if (track.size() < 2)
            continue;
        // A crack opens by its length: one stopped short is the narrower for it.
        true_half *= std::min(1.0, double(track.size() - 1) * step / length);
        half = std::max(true_half, 0.8 * pixel);
        const bool wedge = i % 3 == 0;   // hinged at one end, the other against an older crack
        const double fade = std::exp(-1.8 * age), broad = smooth01((km - 2) / 10);
        const double dark = (0.6 + 0.4 * broad) * fade;
        // Its ridges, where the bake can draw them: up to ~0.3 km on the broad ones.
        const double relief = std::min(0.3, 0.06 * km) * (0.4 + 0.6 * fade) * smooth01((true_half / pixel - 0.8) / 1.2);
        if (dark * std::min(1.0, true_half / half) < 0.002 && relief <= 0)
            continue;
        const double reach = 1.6 * half;
        across.clear();
        const double last = double(track.size() - 1);
        for (std::size_t s = 0; s + 1 < track.size(); s++) {
            const Vec3 p0 = track[s], seg = sub(track[s + 1], p0);
            const double len2 = std::max(dot(seg, seg), 1e-30);
            stamp(
                f, normalized(add(p0, track[s + 1])), half,
                [&](std::size_t t, double) {
                    const int face = int(t / face_px);
                    const std::size_t r = t % face_px;
                    const Vec3 d = cube_texel_direction(face, int(r % std::size_t(f.n)), int(r / std::size_t(f.n)), f.n);
                    const double at = std::clamp(dot(sub(d, p0), seg) / len2, 0.0, 1.0);
                    const Vec3 q = sub(d, add(p0, scale(seg, at)));
                    const double x = std::sqrt(dot(q, q)) / half, way = (double(s) + at) / last;
                    auto it = across.emplace(t, std::make_pair(x, way)).first;
                    if (x < it->second.first)
                        it->second = {x, way};
                },
                reach + 0.5 * std::sqrt(len2));
        }
        for (const auto &[t, near] : across) {
            const double open = crack_open(near.second, wedge);
            const double here = std::max(true_half * open, 0.8 * pixel), share = std::min(1.0, true_half * open / here);
            const double x = near.first * half / here;
            if (x >= 1.6)
                continue;
            float &stain = f.more[t * 4 + 1];
            // Laid over what is there by the share of the texel it covers, so fine ones add up.
            stain = float(stain + std::max(0.0, dark - stain) * share * smooth01(1.6 - x));
            if (relief > 0) {
                const double trough = std::exp(-std::pow(x / 0.28, 2.0)), ridge = std::exp(-std::pow((x - 0.62) / 0.22, 2.0));
                f.height[t] = float(f.height[t] + relief * open * (0.55 * ridge - trough));
            }
        }
    }
}

}   // namespace ecumene::rock
