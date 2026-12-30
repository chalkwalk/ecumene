#include "rock/plates.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <queue>
#include <tuple>

namespace ecumene::rock {

namespace {

// SplitMix64: the same numbers on every machine.
struct Rng {
    uint64_t s;
    uint64_t next()
    {
        uint64_t z = (s += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    double uniform() { return double(next() >> 11) * 0x1.0p-53; }
};

uint64_t mix(uint64_t x)
{
    Rng r{x};
    return r.next();
}

double smooth01(double x)
{
    x = std::clamp(x, 0.0, 1.0);
    return x * x * (3 - 2 * x);
}

Vec3 normalise(Vec3 v)
{
    const double l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    if (!(l > 1e-12))
        return {0, 0, 0};   // no direction (neighbours across that cancel): no convergence, not NaN
    return {v.x / l, v.y / l, v.z / l};
}

Vec3 cross(const Vec3 &a, const Vec3 &b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double dot(const Vec3 &a, const Vec3 &b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

Vec3 random_unit(Rng &r)
{
    const double z = 2 * r.uniform() - 1, a = 2 * M_PI * r.uniform(), s = std::sqrt(std::max(0.0, 1 - z * z));
    return {s * std::cos(a), s * std::sin(a), z};
}

}   // namespace

// A plate's surface velocity at p, km/Myr.
Vec3 velocity(const Plate &q, const Vec3 &p, double R)
{
    const Vec3 w = cross(q.euler_pole, p);
    const double k = q.rate_rad_myr * R;
    return {w.x * k, w.y * k, w.z * k};
}

std::array<double, 9> lattice_turn(uint32_t seed, int octave)
{
    // A point drawn evenly inside the unit 4-ball (drawn in its cube, kept when
    // inside), pushed out to the sphere: an even draw over all rotations. Drawn
    // in the cube and normalised, the cube's corners made the rotations that lay
    // the lattice's axes back along the grid's the likeliest.
    double q[4], l = 0;
    uint64_t h = mix(uint64_t(seed) * 0x9E3779B97F4A7C15ull ^ (uint64_t(octave) + 0x51ED27ull));
    do {
        l = 0;
        for (double &c : q) {
            h = mix(h + 0x9E3779B97F4A7C15ull);
            c = double(h >> 11) * 0x1.0p-52 - 1;
            l += c * c;
        }
    } while (l > 1 || l < 1e-6);
    l = std::sqrt(l);
    const double w = q[0] / l, x = q[1] / l, y = q[2] / l, z = q[3] / l;
    return {1 - 2 * (y * y + z * z), 2 * (x * y - w * z),     2 * (x * z + w * y),
            2 * (x * y + w * z),     1 - 2 * (x * x + z * z), 2 * (y * z - w * x),
            2 * (x * z - w * y),     2 * (y * z + w * x),     1 - 2 * (x * x + y * y)};
}

std::vector<float> value_fbm(const std::vector<Vec3> &dir, uint32_t seed, double base_freq, int octaves, double gain)
{
    // Trilinear value noise on a 3D lattice, read on the sphere; each octave
    // its own lattice, twice the last one's frequency at half its amplitude.
    auto lattice = [&](int64_t x, int64_t y, int64_t z, int oct) {
        uint64_t h = mix(uint64_t(seed) * 0x100000001B3ull + uint64_t(oct));
        h = mix(h ^ uint64_t(x) * 0x9E3779B97F4A7C15ull);
        h = mix(h ^ uint64_t(y) * 0xC2B2AE3D27D4EB4Full);
        h = mix(h ^ uint64_t(z) * 0x165667B19E3779F9ull);
        return double(h >> 11) * 0x1.0p-52 - 1;
    };
    // Each octave's lattice is turned by its own seeded rotation, so the grain
    // a lattice leaves (slopes a little more often along its axes) lies along
    // no axis of the grid the noise is read on, and differs octave to octave.
    std::vector<std::array<double, 9>> turn(std::size_t(std::max(octaves, 0)));
    for (int oct = 0; oct < octaves; oct++)
        turn[std::size_t(oct)] = lattice_turn(seed, oct);
    std::vector<float> out(dir.size());
    for (std::size_t t = 0; t < out.size(); t++) {
        double sum = 0, amp = 1, norm = 0, f = base_freq;
        for (int oct = 0; oct < octaves; oct++, amp *= gain, f *= 2) {
            const std::array<double, 9> &r = turn[std::size_t(oct)];
            const Vec3 &d = dir[t];
            const double rx = r[0] * d.x + r[1] * d.y + r[2] * d.z, ry = r[3] * d.x + r[4] * d.y + r[5] * d.z,
                         rz = r[6] * d.x + r[7] * d.y + r[8] * d.z;
            const double x = rx * f + 0.31 * oct, y = ry * f + 0.17 * oct, z = rz * f + 0.53 * oct;
            const double fx = std::floor(x), fy = std::floor(y), fz = std::floor(z);
            const double u = smooth01(x - fx), v = smooth01(y - fy), w = smooth01(z - fz);
            const int64_t ix = int64_t(fx), iy = int64_t(fy), iz = int64_t(fz);
            double c = 0;
            for (int k = 0; k < 8; k++) {
                const int dx = k & 1, dy = (k >> 1) & 1, dz = (k >> 2) & 1;
                c += (dx ? u : 1 - u) * (dy ? v : 1 - v) * (dz ? w : 1 - w) * lattice(ix + dx, iy + dy, iz + dz, oct);
            }
            sum += amp * c;
            norm += amp;
        }
        out[t] = float(sum / norm * 2);
    }
    return out;
}

std::vector<float> warp_noise(const Grid &g, uint32_t seed, double scale_rad)
{
    return value_fbm(g.dir, seed, 1 / std::max(scale_rad, 1e-6), 3);
}

Vec3 field_normal(const Grid &g, uint32_t t, const std::function<double(uint32_t)> &f, const Vec3 &fallback)
{
    // Least squares over the texel's distinct neighbours in its tangent plane:
    // f(u) - f(t) = g1 x_u + g2 y_u.
    const Vec3 &a = g.dir[t];
    const Vec3 e1 = normalise(cross(std::abs(a.x) < 0.9 ? Vec3{1, 0, 0} : Vec3{0, 1, 0}, a)), e2 = cross(a, e1);
    const double f0 = f(t);
    uint32_t nb[8];
    const int k = neighbours(g, t, nb);
    double sxx = 0, sxy = 0, syy = 0, sxf = 0, syf = 0;
    for (int q = 0; q < k; q++) {
        bool seen = false;   // a cube corner repeats a neighbour
        for (int r = 0; r < q; r++)
            seen = seen || nb[r] == nb[q];
        if (seen)
            continue;
        const Vec3 d = {g.dir[nb[q]].x - a.x, g.dir[nb[q]].y - a.y, g.dir[nb[q]].z - a.z};
        const double x = dot(d, e1), y = dot(d, e2), df = f(nb[q]) - f0;
        sxx += x * x, sxy += x * y, syy += y * y, sxf += x * df, syf += y * df;
    }
    const double det = sxx * syy - sxy * sxy;
    if (det > 0) {
        const double g1 = (syy * sxf - sxy * syf) / det, g2 = (sxx * syf - sxy * sxf) / det;
        const Vec3 n = {g1 * e1.x + g2 * e2.x, g1 * e1.y + g2 * e2.y, g1 * e1.z + g2 * e2.z};
        // A sliver of the other side narrower than a texel can tilt the fit
        // away from the neighbours across; the normal never faces from them.
        if (g1 * g1 + g2 * g2 > 1e-24 && dot(n, fallback) > 0)
            return n;
    }
    return fallback;
}

// Boundaries, distances and convergence, from each texel's plate.
// side(u, A, B): at texel u, how far it is over to plate B's side from A's.
static void find_boundaries(const Grid &g, Plates &p, const std::function<double(uint32_t, uint16_t, uint16_t)> &side)
{
    const std::size_t T = g.dir.size();
    p.to_boundary_km.assign(T, std::numeric_limits<float>::max());
    p.convergence_km_myr.assign(T, 0);
    p.boundary.assign(T, 0);
    p.across.resize(T);
    for (uint32_t t = 0; t < T; t++)
        p.across[t] = t;
    if (p.plate.empty())
        return;

    // Boundary texels: those with a neighbour on another plate. Each takes the
    // closing speed across to that neighbour's plate (the first such, in
    // neighbour order) and the boundary of the two.
    std::map<std::array<uint16_t, 2>, uint16_t> index;
    using Entry = std::tuple<double, uint32_t>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> front;
    std::vector<double> dist(T, std::numeric_limits<double>::infinity());
    for (uint32_t t = 0; t < T; t++) {
        uint32_t nb[8];
        const int k = neighbours(g, t, nb);
        int across = -1;
        Vec3 n = {0, 0, 0};
        double half = 0;
        const Vec3 &a = g.dir[t];
        for (int q = 0; q < k; q++) {
            const uint32_t u = nb[q];
            if (p.id[u] == p.id[t] || (across >= 0 && p.id[u] != across))
                continue;
            // The normal: summed over the neighbours across, on the first plate met.
            if (across < 0)
                p.across[t] = u;
            across = p.id[u];
            n = {n.x + g.dir[u].x - a.x, n.y + g.dir[u].y - a.y, n.z + g.dir[u].z - a.z};
            half = std::max(half, 0.5 * chord_km(g, t, u));
        }
        if (across < 0)
            continue;
        const Plate &A = p.plate[p.id[t]], &B = p.plate[std::size_t(across)];
        // The normal is the gradient of the field that chose between the two
        // plates, side(u, A, B) (rising towards B). The
        // neighbours across a staircase boundary would point along the grid, and
        // flip from texel to texel.
        {
            const uint16_t ia = p.id[t], ib = uint16_t(across);
            n = field_normal(g, t, [&](uint32_t u) { return side(u, ia, ib); }, n);
        }
        const double along = dot(n, a);
        n = normalise({n.x - along * a.x, n.y - along * a.y, n.z - along * a.z});
        const Vec3 va = velocity(A, a, g.radius_km), vb = velocity(B, a, g.radius_km);
        p.convergence_km_myr[t] = float(dot({va.x - vb.x, va.y - vb.y, va.z - vb.z}, n));
        const std::array<uint16_t, 2> key = {std::min(p.id[t], uint16_t(across)), std::max(p.id[t], uint16_t(across))};
        auto it = index.try_emplace(key, uint16_t(index.size())).first;
        p.boundary[t] = it->second;
        dist[t] = half;
        front.emplace(dist[t], t);
    }
    // Number the boundaries in pair order, so they don't depend on the scan.
    p.pairs.clear();
    std::vector<uint16_t> renumber(index.size());
    for (const auto &[key, i] : index) {
        renumber[i] = uint16_t(p.pairs.size());
        p.pairs.push_back(key);
    }
    for (uint32_t t = 0; t < T; t++)
        if (std::isfinite(dist[t]))
            p.boundary[t] = renumber[p.boundary[t]];

    // Every texel takes its nearest boundary texel's values, within its own
    // plate. The distance is straight to that texel (each texel carries its
    // source), not a path over the grid: a path's contours are octagons, and
    // belts and rifts grown from them stood in straight lines along the grid.
    std::vector<uint32_t> source(T);
    std::vector<double> edge(T, 0);   // half a texel: the boundary lies between texels
    for (uint32_t t = 0; t < T; t++)
        source[t] = t, edge[t] = std::isfinite(dist[t]) ? dist[t] : 0;
    while (!front.empty()) {
        auto [d, t] = front.top();
        front.pop();
        if (d > dist[t])
            continue;
        uint32_t nb[8];
        const int k = neighbours(g, t, nb);
        for (int q = 0; q < k; q++) {
            const uint32_t u = nb[q];
            if (p.id[u] != p.id[t])
                continue;
            const double e = edge[source[t]] + chord_km(g, u, source[t]);
            if (e < dist[u]) {
                dist[u] = e;
                p.boundary[u] = p.boundary[t];
                p.convergence_km_myr[u] = p.convergence_km_myr[t];
                p.across[u] = p.across[t];
                source[u] = source[t];
                front.emplace(e, u);
            }
        }
    }
    for (std::size_t t = 0; t < T; t++)
        p.to_boundary_km[t] = std::isfinite(dist[t]) ? float(dist[t]) : std::numeric_limits<float>::max();
}

// `passes` times each texel's mean with its neighbours'.
static std::vector<float> averaged(const Grid &g, std::vector<float> v, int passes)
{
    std::vector<float> next(v.size());
    for (; passes > 0; passes--) {
        for (uint32_t t = 0; t < v.size(); t++) {
            uint32_t nb[8];
            const int m = neighbours(g, t, nb);
            float s = v[t];
            for (int q = 0; q < m; q++)
                s += v[nb[q]];
            next[t] = s / float(m + 1);
        }
        v.swap(next);
    }
    return v;
}

// Which side of the edge between two plates a texel is on, for find_boundaries:
// from the plates as they lie, each its own direction in a space of eight,
// averaged over the ground until only the broad shape of the edges is left.
// (The bends that chose the plates fold back on themselves here and there, and
// their own gradient would turn a closing edge into an opening one.)
static std::function<double(uint32_t, uint16_t, uint16_t)> broad_sides(const Grid &g, const Plates &p)
{
    constexpr int DIM = 8, COARSE_N = 64;
    constexpr double BROAD_KM = 650;
    std::vector<std::array<float, DIM>> own(p.plate.size());
    Rng r{mix(0x73696465ull)};   // "side"
    for (auto &v : own)
        for (float &x : v)
            x = float(r.uniform() * 2 - 1);
    const int n = std::min(g.n, COARSE_N);
    const Grid small = n < g.n ? make_grid(n, g.radius_km) : Grid{};
    const Grid &c = n < g.n ? small : g;
    const double texel_km = g.radius_km * M_PI / 2 / n;
    const int passes = std::clamp(int(std::lround(std::pow(BROAD_KM / texel_km, 2) / 1.33)), 1, 250);
    std::vector<std::vector<float>> f(DIM);
    for (std::size_t d = 0; d < DIM; d++) {
        f[d].resize(p.id.size());
        for (std::size_t t = 0; t < p.id.size(); t++)
            f[d][t] = own[p.id[t]][d];
        if (n < g.n)
            f[d] = downsample_faces(f[d], g.n, n);
        f[d] = averaged(c, std::move(f[d]), passes);
        if (n < g.n)
            f[d] = upsample_faces(f[d], n, g.n);
    }
    return [f = std::move(f), own = std::move(own)](uint32_t u, uint16_t a, uint16_t b) {
        double s = 0;
        for (std::size_t d = 0; d < DIM; d++)
            s += double(f[d][u]) * (double(own[b][d]) - own[a][d]);
        return s;
    };
}

// Leaves each plate in one piece, its largest: what the bends cut off goes to
// the plates around it, from its rim inwards.
static void one_piece(const Grid &g, std::vector<uint16_t> &id, std::size_t plates)
{
    const std::size_t T = id.size();
    std::vector<uint32_t> piece(T, 0), size(1, 0), best(plates, 0);   // pieces from 1; best: each plate's largest
    std::vector<uint32_t> todo;
    uint32_t nb[8];
    for (uint32_t t = 0; t < T; t++) {
        if (piece[t])
            continue;
        const uint32_t k = uint32_t(size.size());
        size.push_back(0);
        piece[t] = k;
        todo.assign(1, t);
        while (!todo.empty()) {
            const uint32_t u = todo.back();
            todo.pop_back();
            size[k]++;
            for (int q = 0, m = neighbours(g, u, nb); q < m; q++)
                if (!piece[nb[q]] && id[nb[q]] == id[t])
                    piece[nb[q]] = k, todo.push_back(nb[q]);
        }
        if (size[k] > size[best[id[t]]])
            best[id[t]] = k;
    }
    std::queue<uint32_t> front;
    std::vector<char> kept(T, 0);
    for (uint32_t t = 0; t < T; t++)
        if (piece[t] == best[id[t]])
            kept[t] = 1, front.push(t);
    while (!front.empty()) {
        const uint32_t t = front.front();
        front.pop();
        for (int q = 0, m = neighbours(g, t, nb); q < m; q++)
            if (!kept[nb[q]])
                kept[nb[q]] = 1, id[nb[q]] = id[t], front.push(nb[q]);
    }
}

Plates assign_plates(const Grid &g, std::vector<Plate> plates, double warp_rad, uint32_t seed)
{
    const std::size_t T = g.dir.size();
    Plates p;
    p.plate = std::move(plates);
    p.id.assign(T, 0);
    p.land.assign(T, 0);
    if (p.plate.empty()) {
        find_boundaries(g, p, {});
        return p;
    }

    std::vector<float> wx, wy, wz;
    if (warp_rad > 0) {
        wx = warp_noise(g, seed * 3 + 0, 0.5);
        wy = warp_noise(g, seed * 3 + 1, 0.5);
        wz = warp_noise(g, seed * 3 + 2, 0.5);
    }
    // The plates are chosen by directions bent at every size, as cracks follow
    // what is weak in the crust.
    constexpr double KINKS_RAD = 0.04, KINKS_ACROSS = 0.16;   // from 1000 km across on Earth down, some 250 km: any more and an edge folds back over itself
    std::vector<float> kx, ky, kz;
    if (warp_rad > 0) {
        kx = value_fbm(g.dir, seed * 3 + 0x6B696E6Bu, 1 / KINKS_ACROSS, 5, 0.8);   // "kink"
        ky = value_fbm(g.dir, seed * 3 + 0x6B696E6Cu, 1 / KINKS_ACROSS, 5, 0.8);
        kz = value_fbm(g.dir, seed * 3 + 0x6B696E6Du, 1 / KINKS_ACROSS, 5, 0.8);
    }
    for (std::size_t t = 0; t < T; t++) {
        Vec3 d = g.dir[t];
        if (warp_rad > 0)
            d = normalise({d.x + warp_rad * wx[t], d.y + warp_rad * wy[t], d.z + warp_rad * wz[t]});
        if (warp_rad > 0)
            d = normalise({d.x + KINKS_RAD * kx[t], d.y + KINKS_RAD * ky[t], d.z + KINKS_RAD * kz[t]});
        double best = -2;
        for (std::size_t q = 0; q < p.plate.size(); q++) {
            const double c = dot(d, p.plate[q].centre);
            if (c > best)
                best = c, p.id[t] = uint16_t(q);
        }
    }
    if (warp_rad > 0) {
        one_piece(g, p.id, p.plate.size());
        find_boundaries(g, p, broad_sides(g, p));
    } else   // straight edges: the bisectors themselves
        find_boundaries(g, p, [&](uint32_t u, uint16_t a, uint16_t b) {
            const Vec3 &A = p.plate[a].centre, &B = p.plate[b].centre;
            return dot(g.dir[u], {B.x - A.x, B.y - A.y, B.z - A.z});
        });
    for (std::size_t t = 0; t < T; t++)
        p.land[t] = p.plate[p.id[t]].continental ? 1.0f : 0.0f;
    return p;
}

std::vector<float> broad_land(const Grid &g, std::vector<float> v)
{
    constexpr double ACROSS_KM = 200;
    const double texel_km = g.radius_km * M_PI / 2 / g.n;
    return averaged(g, std::move(v), std::clamp(int(std::lround(std::pow(ACROSS_KM / texel_km, 2) / 1.33)), 1, 60));
}

// Volcanoes: the top quarter or so of a seeded noise with cells about 120 km across, rising over 30 points of it.
static std::vector<float> volcanoes(const Grid &g, uint32_t seed)
{
    std::vector<float> v = value_fbm(g.dir, seed ^ 0x766F6C63u, g.radius_km / 120, 1);   // "volc"
    std::vector<float> s = v;
    const std::size_t qlo = s.size() * 7 / 10, qhi = s.size() * 97 / 100;
    std::nth_element(s.begin(), s.begin() + qlo, s.end());
    const double lo = s[qlo];
    std::nth_element(s.begin(), s.begin() + qhi, s.end());
    const double hi = std::max(double(s[qhi]), lo + 1e-6);
    for (std::size_t t = 0; t < v.size(); t++)
        v[t] = float(smooth01((v[t] - lo) / (hi - lo)));
    return v;
}

Plates plates_from(const Grid &g, std::vector<Plate> plates, std::vector<uint16_t> id, std::vector<float> land, uint32_t seed)
{
    Plates p;
    p.plate = std::move(plates);
    p.id = std::move(id);
    find_boundaries(g, p, broad_sides(g, p));
    p.land = std::move(land);
    p.volcanic = volcanoes(g, seed);
    p.broad_land = broad_land(g, p.land);
    return p;
}

Plates make_plates(const Grid &g, uint32_t seed, double continents)
{
    if (continents <= 0)
        return assign_plates(g, {}, 0, seed);
    Rng r{mix(uint64_t(seed) ^ 0x706C61746573ull)};   // "plates"
    const int count = 8 + int(r.next() % 7);
    std::vector<Plate> plates(static_cast<std::size_t>(count));
    for (Plate &q : plates) {
        q.centre = random_unit(r);
        q.euler_pole = random_unit(r);
        q.rate_rad_myr = 0.003 + 0.012 * r.uniform();
        q.continental = false;
    }
    Plates p = assign_plates(g, plates, 0.15, seed);

    // Continents: a warped fractal field, its top `target` share by area
    // continental, with a ramp at the edge (shelves). Plates carry it; its
    // coasts cross them.
    const double target = 0.42 * smooth01(continents / 0.8);   // Earth: 41% continental crust, shelves included
    const std::vector<float> wx = value_fbm(g.dir, seed * 7 + 1, 1.5, 4), wy = value_fbm(g.dir, seed * 7 + 2, 1.5, 4),
                             wz = value_fbm(g.dir, seed * 7 + 3, 1.5, 4);
    std::vector<Vec3> warped(g.dir.size());
    for (std::size_t t = 0; t < warped.size(); t++)
        warped[t] = normalise({g.dir[t].x + 0.25 * wx[t], g.dir[t].y + 0.25 * wy[t], g.dir[t].z + 0.25 * wz[t]});
    // (Halving with each octave would make its contours smooth; Earth's coasts are not.)
    constexpr double ROUGH = 0.68;
    const std::vector<float> field = value_fbm(warped, seed * 7 + 4, 1.0, 9, ROUGH);
    std::vector<std::size_t> idx(field.size());
    for (std::size_t i = 0; i < idx.size(); i++)
        idx[i] = i;
    std::sort(idx.begin(), idx.end(), [&](std::size_t a, std::size_t b) { return field[a] > field[b] || (field[a] == field[b] && a < b); });
    double total = 0, acc = 0;
    for (double a : g.area_km2)
        total += a;
    double threshold = std::numeric_limits<double>::infinity();
    for (std::size_t i : idx) {
        if (acc >= target * total)
            break;
        acc += g.area_km2[i];
        threshold = field[i];
    }
    constexpr double RAMP = 0.06;   // in the field's units: about 150 km of shelf on Earth
    for (std::size_t t = 0; t < field.size(); t++)
        p.land[t] = target > 0 ? float(smooth01((field[t] - threshold) / RAMP + 0.5)) : 0.0f;
    p.volcanic = volcanoes(g, seed);
    p.broad_land = broad_land(g, p.land);
    (void)r;
    return p;
}

std::vector<Belt> belts(const Plates &p, uint32_t seed, double span_myr)
{
    Rng r{mix(uint64_t(seed) ^ 0x62656C7473ull)};   // "belts"
    const std::size_t B = p.pairs.size();
    std::vector<Belt> out(B);
    // A seeded order: the first is still active at the end, the second ended
    // before half the span, and the rest by chance, a third of them young.
    std::vector<std::size_t> order(B);
    for (std::size_t i = 0; i < B; i++)
        order[i] = i;
    for (std::size_t i = B; i > 1; i--)
        std::swap(order[i - 1], order[r.next() % i]);
    for (std::size_t k = 0; k < B; k++) {
        const double u = r.uniform(), v = r.uniform(), w = r.uniform();
        const bool young = k == 0 || (k > 1 && u < 1.0 / 3);
        Belt &b = out[order[k]];
        if (young) {
            b.start_myr = span_myr * (0.2 + 0.6 * v);
            b.end_myr = span_myr * 1.001 + 1;   // past the end
        } else {
            const double length = span_myr * (0.15 + 0.25 * w);
            const double latest_end = k == 1 ? 0.45 * span_myr : 0.9 * span_myr;
            b.end_myr = length + v * std::max(0.0, latest_end - length);
            b.start_myr = b.end_myr - length;
        }
    }
    return out;
}

double floor_depth_km(double age_myr)
{
    const double t = std::max(0.0, age_myr);
    return t < 20 ? 2.6 + 0.365 * std::sqrt(t) : 5.651 - 2.473 * std::exp(-0.0278 * t);
}

std::vector<float> floor_age_myr(const Plates &p, const std::vector<Belt> &b, const Grid &g, double t_myr)
{
    const std::size_t T = g.dir.size();
    std::vector<float> age(T, float(OLD_FLOOR_MYR));
    if (p.plate.empty() || p.land.size() != T) {
        return age;
    }
    // The ridges: texels with a neighbour on another plate, at an opening
    // oceanic boundary active now. Then outward within each plate, each texel
    // carrying its source, so the distance is straight, not along the grid.
    using Entry = std::tuple<double, uint32_t>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> front;
    std::vector<double> dist(T, std::numeric_limits<double>::infinity());
    std::vector<uint32_t> source(T);
    for (uint32_t t = 0; t < T; t++) {
        source[t] = t;
        const uint16_t k = p.boundary[t];
        if (p.convergence_km_myr[t] >= 0 || p.land[t] >= 0.5f || k >= b.size() || t_myr < b[k].start_myr ||
            t_myr > b[k].end_myr)
            continue;
        uint32_t nb[8];
        const int n = neighbours(g, t, nb);
        bool edge = false;
        for (int q = 0; q < n; q++)
            edge = edge || (p.id[nb[q]] != p.id[t] && p.land[nb[q]] < 0.5f);
        if (!edge)
            continue;
        dist[t] = 0;
        front.emplace(0.0, t);
    }
    while (!front.empty()) {
        auto [d, t] = front.top();
        front.pop();
        if (d > dist[t])
            continue;
        uint32_t nb[8];
        const int n = neighbours(g, t, nb);
        for (int q = 0; q < n; q++) {
            const uint32_t u = nb[q];
            if (p.id[u] != p.id[t])
                continue;
            const double e = chord_km(g, u, source[t]);
            if (e < dist[u]) {
                dist[u] = e;
                source[u] = source[t];
                front.emplace(e, u);
            }
        }
    }
    for (std::size_t t = 0; t < T; t++) {
        if (!std::isfinite(dist[t]))
            continue;
        const double half = 0.5 * std::abs(double(p.convergence_km_myr[source[t]]));   // km/Myr: mm a year
        age[t] = float(half > 0 ? std::min(OLD_FLOOR_MYR, dist[t] / half) : OLD_FLOOR_MYR);
    }
    return age;
}

std::vector<float> crust_km(const Plates &p, const Grid &g, double continents, const std::vector<float> *floor_age)
{
    const std::size_t T = g.dir.size();
    std::vector<float> out(T, 0);
    if (p.plate.empty())
        return out;
    const double s = smooth01(continents / 0.8);
    constexpr double LAND = 0.8, OCEAN = -4.5;
    std::vector<double> ocean(T, OCEAN);
    if (floor_age && floor_age->size() == T) {
        double sum = 0, area = 0;
        for (std::size_t t = 0; t < T; t++)
            if (p.land[t] < 0.5f) {
                const double a = g.area_km2[t] * (1 - double(p.land[t]));   // as much of it as is floor, not shelf
                sum += floor_depth_km((*floor_age)[t]) * a;
                area += a;
            }
        const double shift = area > 0 ? sum / area + OCEAN : 0;   // the deep floors' mean back to OCEAN
        for (std::size_t t = 0; t < T; t++)
            ocean[t] = -floor_depth_km((*floor_age)[t]) + shift;
    }
    for (std::size_t t = 0; t < T; t++)
        out[t] = float((ocean[t] + (LAND - ocean[t]) * double(p.land[t])) * s);
    return out;
}

std::vector<float> uplift_km_myr(const Plates &p, const std::vector<Belt> &b, const Grid &g, double t_myr,
                                 std::vector<float> *arc)
{
    constexpr double ARC_KM = 150;      // the volcanic front stands this far behind the trench
    constexpr double ARC_WIDTH_KM = 60;
    const std::size_t T = g.dir.size();
    std::vector<float> out(T, 0);
    if (arc)
        arc->assign(T, 0);
    if (p.plate.empty() || p.pairs.empty())
        return out;
    // What meets at a boundary is the crust at large, not each bay and headland's.
    const std::vector<float> &crust = p.broad_land.size() == T ? p.broad_land : p.land;
    for (std::size_t t = 0; t < T; t++) {
        const uint16_t k = p.boundary[t];
        if (k >= b.size() || t_myr < b[k].start_myr || t_myr >= b[k].end_myr)
            continue;
        const auto &pr = p.pairs[k];
        const bool mine = crust[t] > 0.5f, theirs = crust[p.across[t]] > 0.5f;
        const double conv = p.convergence_km_myr[t];
        const double d = p.to_boundary_km[t];
        if (conv >= 0 && !mine && !theirs) {
            // Ocean under ocean: which goes under is the pair's own (a hash
            // standing in for which floor is older and heavier).
            const uint16_t over = (mix(uint64_t(pr[0]) * 131 + pr[1]) & 1) ? pr[0] : pr[1];
            if (p.id[t] != over)
                continue;
            const double x = (d - ARC_KM) / ARC_WIDTH_KM;
            const double u = 0.02 * conv * std::exp(-x * x);
            if (arc)
                (*arc)[t] = float(u);
            else
                out[t] = float(u * (p.volcanic.empty() ? 1.0f : p.volcanic[t]));
            continue;
        }
        double w;
        if (mine && theirs)
            w = 400;
        else if (mine || theirs)
            w = 200;
        else
            w = 100;
        double u = 0.02 * std::abs(conv) * std::exp(-(d / w) * (d / w));
        if (conv >= 0) {
            if (!mine && theirs)
                u = 0;   // the ocean goes under; the continent rises
        } else
            u *= mine ? -0.3 : 0.0;   // rifts sink; a ridge's swell is in the ocean floor's mean depth already
        out[t] = float(u);
    }
    return out;
}

}   // namespace ecumene::rock
