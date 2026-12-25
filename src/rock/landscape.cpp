#include "rock/landscape.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>
#include <tuple>
#include <unordered_map>

namespace ecumene::rock {

namespace {

constexpr double NO_LAKE = -std::numeric_limits<double>::infinity();

// A uniform number in [0, 1) from a seed and a texel (SplitMix64's finaliser).
double unit_hash(uint32_t seed, uint32_t t)
{
    uint64_t z = (uint64_t(seed) << 32 | t) + 0x9E3779B97F4A7C15ull;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    z ^= z >> 31;
    return double(z >> 11) * 0x1.0p-53;
}

uint32_t texel_at(const Vec3 &d, int n)
{
    FacePoint p = cube_face_point(d);
    int i = std::clamp(int((p.a * 0.5 + 0.5) * n), 0, n - 1), j = std::clamp(int((p.b * 0.5 + 0.5) * n), 0, n - 1);
    return uint32_t((std::size_t(p.face) * std::size_t(n) + std::size_t(j)) * std::size_t(n) + std::size_t(i));
}

// What the rivers bring past a full stretch of shelf goes on: waves and
// currents keep it moving to the nearest water deeper than their base, so
// shelves build outward from the rivers' mouths. `spare`: what each sea texel
// could not take, km3; `z`: the heights, filled here. Returns what left: onto a
// floor that plates carry off, or with no room.
double spread_offshore(const Grid &g, std::vector<double> &z, std::vector<double> &spare, const Rates &k)
{
    constexpr int ROUNDS = 40;   // each fills the nearest room; a full one's rest goes on in the next
    constexpr uint32_t FAR = std::numeric_limits<uint32_t>::max();
    constexpr double FULL_KM = 1e-6;
    const std::size_t T = z.size();
    const double base = k.sea_km - k.wave_base_km, deep = k.sea_km - k.trench_km;
    double left = 0, gone = 0;
    for (double v : spare)
        left += v;
    const double enough = 1e-6 * left;
    // The room over a texel: up to the waves' base, no steeper than sediment
    // stands above its deepest neighbour.
    auto room = [&](uint32_t t) {
        double top = base;
        if (z[t] >= top)
            return 0.0;
        if (z[t] < deep)
            return 1.0;   // it takes all that comes
        const uint32_t *nb = &g.nb[std::size_t(t) * 8];
        for (int q = 0; q < g.nbn[t]; q++)
            top = std::min(top, z[nb[q]] + k.sea_slope * chord_km(g, t, nb[q]));
        return top - z[t] > FULL_KM ? (top - z[t]) * g.area_km2[t] : 0.0;
    };
    std::vector<double> space(T, 0.0);
    for (uint32_t t = 0; t < T; t++)
        if (z[t] < k.sea_km)
            space[t] = room(t);
    std::vector<uint32_t> ring(T), line;
    for (int round = 0; round < ROUNDS && left > enough; round++) {
        // Steps to the nearest room, over the sea.
        std::fill(ring.begin(), ring.end(), FAR);
        line.clear();
        for (uint32_t t = 0; t < T; t++)
            if (space[t] > 0)
                ring[t] = 0, line.push_back(t);
        for (std::size_t i = 0; i < line.size(); i++) {
            const uint32_t t = line[i];
            for (int q = 0; q < g.nbn[t]; q++) {
                const uint32_t u = g.nb[std::size_t(t) * 8 + std::size_t(q)];
                if (ring[u] == FAR && z[u] < k.sea_km)
                    ring[u] = ring[t] + 1, line.push_back(u);
            }
        }
        // Farthest first, each passes all it holds toward the room.
        left = 0;
        std::vector<uint32_t> filled;
        for (std::size_t i = line.size(); i-- > 0;) {
            const uint32_t t = line[i], *nb = &g.nb[std::size_t(t) * 8];
            if (spare[t] <= 0)
                continue;
            if (ring[t] == 0) {
                if (z[t] < deep) {
                    gone += spare[t];
                    spare[t] = 0;
                    continue;
                }
                const double laid = std::min(spare[t], space[t]);
                z[t] += laid / g.area_km2[t];
                spare[t] -= laid;
                left += spare[t];
                filled.push_back(t);
                continue;
            }
            double out = 0;
            for (int q = 0; q < g.nbn[t]; q++)
                if (ring[nb[q]] < ring[t])
                    out += 1 / chord_km(g, t, nb[q]);
            for (int q = 0; q < g.nbn[t]; q++)
                if (ring[nb[q]] < ring[t])
                    spare[nb[q]] += spare[t] / (chord_km(g, t, nb[q]) * out);
            spare[t] = 0;
        }
        for (uint32_t t : filled) {   // what was filled, and what it now holds up
            space[t] = room(t);
            for (int q = 0; q < g.nbn[t]; q++) {
                const uint32_t u = g.nb[std::size_t(t) * 8 + std::size_t(q)];
                if (z[u] < k.sea_km)
                    space[u] = room(u);
            }
        }
    }
    left = 0;
    for (double v : spare)   // no room left, or a landlocked water with none
        left += v;
    return gone + left;
}

}   // namespace

Grid make_grid(int n, double radius_km)
{
    Grid g;
    g.n = n;
    g.radius_km = radius_km;
    const std::size_t T = std::size_t(6) * std::size_t(n) * std::size_t(n);
    g.dir.resize(T);
    g.area_km2.resize(T);
    g.nb.resize(T * 8);
    g.nbn.resize(T);
    const double R2 = radius_km * radius_km;
    for (int f = 0; f < 6; f++)
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++) {
                const std::size_t t = (std::size_t(f) * std::size_t(n) + std::size_t(j)) * std::size_t(n) + std::size_t(i);
                g.dir[t] = cube_texel_direction(f, i, j, n);
                g.area_km2[t] = cube_texel_solid_angle(i, j, n) * R2;
                uint32_t found[8];
                int k = 0;
                for (int dj = -1; dj <= 1; dj++)
                    for (int di = -1; di <= 1; di++) {
                        if (!di && !dj)
                            continue;
                        const int x = i + di, y = j + dj;
                        uint32_t u;
                        if (x >= 0 && y >= 0 && x < n && y < n)
                            u = uint32_t((std::size_t(f) * std::size_t(n) + std::size_t(y)) * std::size_t(n) + std::size_t(x));
                        else
                            u = texel_at(cube_texel_direction(f, x, y, n), n);
                        if (u == t || std::find(found, found + k, u) != found + k)
                            continue;   // past a corner, two offsets land on one texel
                        found[k++] = u;
                    }
                g.nbn[t] = uint8_t(k);
                for (int q = 0; q < 8; q++)
                    g.nb[t * 8 + std::size_t(q)] = found[std::min(q, k - 1)];
            }
    return g;
}

int neighbours(const Grid &g, uint32_t t, uint32_t out[8])
{
    const int k = g.nbn[t];
    std::copy_n(&g.nb[std::size_t(t) * 8], k, out);
    return k;
}

double chord_km(const Grid &g, uint32_t a, uint32_t b)
{
    const Vec3 &p = g.dir[a], &q = g.dir[b];
    const double x = p.x - q.x, y = p.y - q.y, z = p.z - q.z;
    return std::sqrt(x * x + y * y + z * z) * g.radius_km;
}

Routing route(const Grid &g, const std::vector<float> &h, const std::vector<float> &rain, double sea_km, uint32_t seed)
{
    const std::size_t T = g.dir.size();
    Routing r;
    r.receiver.resize(T);
    r.lake_level.assign(T, NO_LAKE);
    auto sea = [&](uint32_t t) { return double(h[t]) < sea_km; };

    // Steepest descent; the sea's texels are outlets.
    for (uint32_t t = 0; t < T; t++) {
        r.receiver[t] = t;
        if (sea(t))
            continue;
        double best = 0, w[8], total = 0;
        const uint32_t *nb = &g.nb[std::size_t(t) * 8];
        for (int k = 0; k < g.nbn[t]; k++) {
            const double L = chord_km(g, t, nb[k]), s = (double(h[t]) - double(h[nb[k]])) / L;
            w[k] = s > 0 ? s * s * s * s / L : 0;   // per unit length: a diagonal step goes sqrt(2) further
            total += w[k];
            if (s > best)
                best = s, r.receiver[t] = nb[k];
        }
        if (seed && total > 0) {
            double pick = unit_hash(seed, t) * total;
            for (int k = 0; k < g.nbn[t]; k++)
                if (w[k] > 0 && (pick -= w[k]) <= 0) {
                    r.receiver[t] = nb[k];
                    break;
                }
        }
    }

    // Basins: each texel takes its root's. The sea's texels are one basin (0);
    // with no sea, the lowest texel's basin is the outlet.
    constexpr uint32_t NONE = std::numeric_limits<uint32_t>::max();
    std::vector<uint32_t> basin(T, NONE), pit;   // pit[b]: the basin's root texel
    bool any_sea = false;
    for (uint32_t t = 0; t < T; t++)
        any_sea |= sea(t);
    pit.push_back(NONE);   // basin 0: the sea, or the lowest basin
    if (!any_sea) {
        uint32_t low = 0;
        for (uint32_t t = 1; t < T; t++)
            if (h[t] < h[low])
                low = t;
        basin[low] = 0;
        pit[0] = low;
    }
    for (uint32_t t = 0; t < T; t++)
        if (r.receiver[t] == t && basin[t] == NONE) {
            if (sea(t))
                basin[t] = 0;
            else {
                basin[t] = uint32_t(pit.size());
                pit.push_back(t);
            }
        }
    std::vector<uint32_t> path;
    for (uint32_t t = 0; t < T; t++) {
        uint32_t u = t;
        path.clear();
        while (basin[u] == NONE) {
            path.push_back(u);
            u = r.receiver[u];
        }
        for (uint32_t p : path)
            basin[p] = basin[u];
    }

    // The lowest pass between each pair of basins: (height, the texel on each side).
    struct Pass {
        double height;
        uint32_t a, b;   // a in the lower-numbered basin
    };
    const std::size_t B = pit.size();
    if (B > 1) {
        std::unordered_map<uint64_t, Pass> best;
        best.reserve(B * 4);
        for (uint32_t t = 0; t < T; t++) {
            const uint32_t *nb = &g.nb[std::size_t(t) * 8];
            for (int k = 0; k < g.nbn[t]; k++) {
                const uint32_t u = nb[k];
                if (basin[u] <= basin[t])
                    continue;   // each pair once, from the lower basin's side
                const double ph = std::max(double(h[t]), double(h[u]));
                const uint64_t key = (uint64_t(basin[t]) << 32) | basin[u];
                auto [it, fresh] = best.try_emplace(key, Pass{ph, t, u});
                if (!fresh && std::tie(ph, t, u) < std::tie(it->second.height, it->second.a, it->second.b))
                    it->second = Pass{ph, t, u};
            }
        }
        // Adjacency, in a fixed order.
        struct Edge {
            uint32_t other;
            double height;
            uint32_t mine, theirs;
        };
        std::vector<std::vector<Edge>> adj(B);
        std::vector<std::pair<uint64_t, Pass>> edges(best.begin(), best.end());
        std::sort(edges.begin(), edges.end(), [](const auto &x, const auto &y) { return x.first < y.first; });
        for (const auto &[key, p] : edges) {
            const uint32_t ba = uint32_t(key >> 32), bb = uint32_t(key & 0xffffffffu);
            adj[ba].push_back({bb, p.height, p.a, p.b});
            adj[bb].push_back({ba, p.height, p.b, p.a});
        }
        // Prim from basin 0, lowest pass first. Each basin joins through the
        // pass to the tree; its pit drains to the texel across that pass.
        std::vector<double> level(B, NO_LAKE);
        std::vector<uint8_t> joined(B, 0);
        using Entry = std::tuple<double, uint32_t, uint32_t, uint32_t>;   // height, basin, its texel, the tree's texel
        std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> front;
        auto join = [&](uint32_t b) {
            joined[b] = 1;
            for (const Edge &e : adj[b])
                if (!joined[e.other])
                    front.emplace(e.height, e.other, e.theirs, e.mine);
        };
        join(0);
        std::vector<uint32_t> parent_texel(B, NONE);
        while (!front.empty()) {
            auto [ph, b, mine, theirs] = front.top();
            front.pop();
            if (joined[b])
                continue;
            (void)mine;
            level[b] = std::max(ph, level[basin[theirs]]);
            r.receiver[pit[b]] = theirs;
            join(b);
        }
        for (uint32_t t = 0; t < T; t++)
            if (basin[t] != 0 && double(h[t]) < level[basin[t]])
                r.lake_level[t] = level[basin[t]];
        for (uint32_t b = 1; b < B; b++)
            r.lake_level[pit[b]] = std::max(level[b], double(h[pit[b]]));   // a pit is always a lake
    }
    for (uint32_t t = 0; t < T; t++)
        if (sea(t))
            r.lake_level[t] = sea_km;

    // Order: a walk down from the outlets, every texel after its receiver.
    std::vector<uint32_t> first(T + 1, 0), kids(T);
    for (uint32_t t = 0; t < T; t++)
        if (r.receiver[t] != t)
            first[r.receiver[t] + 1]++;
    for (std::size_t t = 0; t < T; t++)
        first[t + 1] += first[t];
    {
        std::vector<uint32_t> fill(first.begin(), first.end() - 1);
        for (uint32_t t = 0; t < T; t++)
            if (r.receiver[t] != t)
                kids[fill[r.receiver[t]]++] = t;
    }
    r.order.reserve(T);
    std::vector<uint32_t> stack;
    for (uint32_t t = 0; t < T; t++) {
        if (r.receiver[t] != t)
            continue;
        stack.push_back(t);
        while (!stack.empty()) {
            const uint32_t u = stack.back();
            stack.pop_back();
            r.order.push_back(u);
            for (uint32_t k = first[u]; k < first[u + 1]; k++)
                stack.push_back(kids[k]);
        }
    }

    r.wet_km2.resize(T);
    for (uint32_t t = 0; t < T; t++)
        r.wet_km2[t] = double(rain[t]) * g.area_km2[t];
    for (std::size_t k = T; k-- > 0;) {
        const uint32_t t = r.order[k];
        if (r.receiver[t] != t)
            r.wet_km2[r.receiver[t]] += r.wet_km2[t];
    }
    return r;
}

void step(const Grid &g, std::vector<float> &h, std::vector<float> &sediment, const std::vector<float> &uplift_km_myr,
          const std::vector<float> &erodibility, const std::vector<float> &rain, const Rates &k, Routing &r)
{
    (void)rain;
    const std::size_t T = h.size();
    std::vector<double> h0(T), c(T), d(T), alpha(T, 0), beta(T, 0), z(T);
    for (std::size_t t = 0; t < T; t++)
        h0[t] = double(h[t]) + k.dt_myr * double(uplift_km_myr[t]);

    // A river falls to the sea's surface, not to the floor under it: its mouth's
    // receiver stands at the sea's level however deep it lies.
    auto mouth = [&](uint32_t rcv) { return r.receiver[rcv] == rcv && double(h[rcv]) < k.sea_km; };
    auto shore = [&](uint32_t rcv) { return std::max(k.sea_km, h0[rcv]); };

    // Pass 1, upstream first: each texel's height as c + d * (its receiver's),
    // and the sediment it passes on as alpha + beta * (its receiver's height).
    // alpha/beta hold, until a texel is reached, the sums over its children.
    r.to_sea_km3 = 0;
    std::vector<double> spare;   // what the sea by the shore had no room for
    for (std::size_t q = T; q-- > 0;) {
        const uint32_t t = r.order[q], rcv = r.receiver[t];
        const double a = g.area_km2[t], ain = alpha[t], bin = beta[t];
        double ao, bo;
        if (r.lake_level[t] > NO_LAKE || rcv == t) {
            // Water: what arrives settles, up to the water's surface; the rest goes on.
            // The sea fills to its wave base, not its surface: a shelf stays
            // under water when the sea falls a little, so no plain stands at
            // the sea's own level for the coast to wander over.
            const bool sea = rcv == t && double(h[t]) < k.sea_km;
            const double level = sea ? k.sea_km - k.wave_base_km : r.lake_level[t];
            const double top = std::max(level, h0[t]);
            double v = (h0[t] + ain / a) / (1 - bin / a);
            if (v > top) {
                v = top;
                ao = ain + bin * v - a * (v - h0[t]);
            } else
                ao = 0;
            bo = 0;
            c[t] = v;
            d[t] = 0;
        } else {
            const double Q = r.wet_km2[t];
            const double F = Q > 0 ? k.dt_myr * k.K * double(erodibility[t]) * std::pow(Q, k.m) / chord_km(g, t, rcv) : 0;
            // Deposition per unit of water (Yuan's G / pA), at most all that
            // arrives: past 1/a a texel would lay down more than reaches it,
            // and the sediment it passed on would turn negative and grow
            // down the channel (a nearly rainless world).
            const double G = Q > 0 ? std::min(k.G / Q, 1 / a) : 0;
            const double D = 1 + F - G * bin;
            c[t] = (h0[t] + G * ain) / D;
            d[t] = F / D;
            ao = ain + a * h0[t] + (bin - a) * c[t];
            bo = (bin - a) * d[t];
            if (mouth(rcv)) {   // its base is known: nothing depends on the floor's height
                c[t] += d[t] * shore(rcv), ao += bo * shore(rcv);
                d[t] = bo = 0;
            }
        }
        if (rcv == t && double(h[t]) < k.sea_km && ao > 0) {
            if (spare.empty())
                spare.assign(T, 0.0);
            spare[t] = ao;
        } else if (rcv == t)
            r.to_sea_km3 += ao;
        else {
            alpha[rcv] += ao;
            beta[rcv] += bo;
        }
    }
    // Pass 2, from the outlets.
    for (uint32_t t : r.order)
        z[t] = c[t] + d[t] * (r.receiver[t] == t ? 0.0 : z[r.receiver[t]]);
    if (!spare.empty())
        r.to_sea_km3 += spread_offshore(g, z, spare, k);

    // Hillslopes: implicit diffusion over the land, Gauss-Seidel; they too
    // creep down to the shore, not to the sea's floor.
    const std::vector<double> carved = z;
    if (k.D_km2_myr > 0)
        for (int sweep = 0; sweep < 3; sweep++)
            for (uint32_t t = 0; t < T; t++) {
                if (z[t] <= k.sea_km)
                    continue;
                const uint32_t *nb = &g.nb[std::size_t(t) * 8];
                double wsum = 0, hsum = 0;
                for (int q = 0; q < g.nbn[t]; q++) {
                    const double L = chord_km(g, t, nb[q]);
                    const double w = 1 / (2 * L * L);
                    wsum += w;
                    hsum += w * std::max(z[nb[q]], k.sea_km);
                }
                const double s = k.dt_myr * k.D_km2_myr;
                z[t] = (carved[t] + s * hsum) / (1 + s * wsum);
            }

    for (std::size_t t = 0; t < T; t++) {
        sediment[t] = float(std::max(0.0, double(sediment[t]) + z[t] - h0[t]));
        h[t] = float(z[t]);
    }
}

Routing advance(const Grid &g, std::vector<float> &h, std::vector<float> &sediment, const std::vector<float> &uplift_km_myr,
                const std::vector<float> &erodibility, const std::vector<float> &rain, const Rates &k, uint32_t seed)
{
    std::vector<float> lifted(h.size());
    for (std::size_t t = 0; t < h.size(); t++)
        lifted[t] = float(double(h[t]) + k.dt_myr * double(uplift_km_myr[t]));
    Routing r = route(g, lifted, rain, k.sea_km, seed);
    step(g, h, sediment, uplift_km_myr, erodibility, rain, k, r);
    return r;
}

}   // namespace ecumene::rock
