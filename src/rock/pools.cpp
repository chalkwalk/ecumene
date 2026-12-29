#include "rock/pools.hpp"
#include "rock/plates.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <utility>

namespace ecumene::rock {

namespace {

constexpr uint32_t NONE = 0xffffffffu;

// A hollow: a lone one, or the two that join where their pass drowns. Its own
// texels are those it takes on after that, lowest first.
struct Hollow {
    uint32_t parent = NONE, a = NONE, b = NONE;   // the hollows inside it
    uint32_t into_a = NONE, into_b = NONE;        // the lone hollows that what spills over the pass runs down to
    uint32_t first = 0, count = 0;                // its own texels, in `texels`
    uint32_t from = 0, to = 0;                    // the lone hollows in it, a run of `rank`
    double pass_km = 0;                           // the pass between a and b
    double area = 0, ground = 0;                  // of all in it, and its ground's volume over height 0
    double comes = 0, turns = 0;                  // what falls and runs in, a year, all in it dry; and how much less, all in it drowned (<= 0)
};

struct Supply {
    uint32_t at;   // the lone hollow it runs down to
    double km3;
};

}   // namespace

Pools pool_lakes(const Grid &g, const std::vector<float> &h, const std::vector<float> &rain, const std::vector<float> &loss, double water_km)
{
    const std::size_t T = h.size();
    Pools out;
    out.level_km.assign(T, NO_POOL);
    double sphere = 0;
    for (double a : g.area_km2)
        sphere += a;
    const double want = water_km * sphere;
    if (!(want > 0) || T == 0)
        return out;

    // The hollows, by raising the water everywhere at once: a texel lower than
    // all beside it begins one, and one between two joins them.
    std::vector<uint32_t> order(T);
    std::iota(order.begin(), order.end(), 0u);
    std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) { return h[a] != h[b] ? h[a] < h[b] : a < b; });
    std::vector<Hollow> hollows;
    std::vector<uint32_t> joined;                     // union-find over hollows: the outermost so far
    std::vector<uint32_t> in(T, NONE), drains(T);   // each texel's hollow, and the lone one its rain runs to
    auto outermost = [&](uint32_t k) {
        while (joined[k] != k)
            k = joined[k] = joined[joined[k]];
        return k;
    };
    for (uint32_t t : order) {
        uint32_t home = NONE;
        const uint32_t *nb = &g.nb[std::size_t(t) * 8];
        double steepest = -1;
        for (int k = 0; k < g.nbn[t]; k++)
            if (in[nb[k]] != NONE)
                if (const double s = (double(h[t]) - h[nb[k]]) / chord_km(g, t, nb[k]); s > steepest)
                    steepest = s, drains[t] = drains[nb[k]];
        for (int k = 0; k < g.nbn[t]; k++) {
            if (in[nb[k]] == NONE)
                continue;
            const uint32_t there = outermost(in[nb[k]]);
            if (home == NONE) {
                home = there;
            } else if (there != home) {
                Hollow both;
                both.a = home, both.b = there, both.pass_km = h[t];
                both.into_b = drains[nb[k]];
                for (int q = 0; q < g.nbn[t]; q++)
                    if (in[nb[q]] != NONE && outermost(in[nb[q]]) == home)
                        both.into_a = drains[nb[q]];
                const uint32_t id = uint32_t(hollows.size());
                hollows[home].parent = hollows[there].parent = id;
                joined[home] = joined[there] = id;
                joined.push_back(id), hollows.push_back(both);
                home = id;
            }
        }
        if (home == NONE) {
            home = drains[t] = uint32_t(hollows.size());
            joined.push_back(home), hollows.push_back({});
        }
        in[t] = home, hollows[home].count++;
    }
    const std::size_t H = hollows.size();
    const uint32_t root = uint32_t(H - 1);
    std::vector<uint32_t> texels(T), next(H);
    for (std::size_t k = 0, at = 0; k < H; at += hollows[k].count, k++)
        hollows[k].first = next[k] = uint32_t(at);
    for (uint32_t t : order)
        texels[next[in[t]]++] = t;
    // The lone hollows in order, so that those in any other are a run of them.
    std::vector<uint32_t> rank(H, 0), stack{root};
    uint32_t ranks = 0;
    while (!stack.empty()) {
        const uint32_t k = stack.back();
        stack.pop_back();
        if (hollows[k].a == NONE)
            rank[k] = ranks++;
        else
            stack.push_back(hollows[k].b), stack.push_back(hollows[k].a);
    }
    for (std::size_t k = 0; k < H; k++) {   // inner before outer, as they were made
        Hollow &o = hollows[k];
        for (uint32_t q = o.first; q < o.first + o.count; q++)
            o.area += g.area_km2[texels[q]], o.ground += g.area_km2[texels[q]] * double(h[texels[q]]);
        if (o.a == NONE) {
            o.from = rank[k], o.to = rank[k] + 1;
        } else {
            const Hollow &a = hollows[o.a], &b = hollows[o.b];
            o.area += a.area + b.area, o.ground += a.ground + b.ground;
            o.from = std::min(a.from, b.from), o.to = std::max(a.to, b.to);
        }
    }

    // With the air `s` times as wet: what each texel's ground sheds (Turc and
    // Pike's kind of curve, from none in the dry to all in the wet), and what a
    // lake over it would gain or lose.
    std::vector<double> turns(T);
    std::vector<float> levels(H);
    auto fill = [&](double s) {
        for (Hollow &o : hollows)
            o.comes = o.turns = 0;
        for (std::size_t t = 0; t < T; t++) {
            const double falls = s * rain[t], dries = std::max(double(loss[t]), 1e-9), sheds = falls * falls / (falls + dries);
            hollows[drains[t]].comes += sheds * g.area_km2[t];
            hollows[in[t]].turns += turns[t] = (falls - dries - sheds) * g.area_km2[t];
        }
        for (Hollow &o : hollows)
            if (o.a != NONE)
                o.comes += hollows[o.a].comes + hollows[o.b].comes, o.turns += hollows[o.a].turns + hollows[o.b].turns;
        // From the outermost in: one that drowns both its hollows holds one
        // lake; else one that is full spills into the other, or each has its own.
        std::fill(levels.begin(), levels.end(), NO_POOL);
        double held = 0;
        std::vector<std::pair<uint32_t, std::vector<Supply>>> todo;
        todo.push_back({root, {}});
        while (!todo.empty()) {
            auto [k, given] = std::move(todo.back());
            todo.pop_back();
            const Hollow &o = hollows[k];
            double comes = o.comes, area = 0, ground = 0;
            for (const Supply &x : given)
                comes += x.km3;
            if (o.a != NONE) {
                const Hollow &a = hollows[o.a], &b = hollows[o.b];
                std::vector<Supply> to_a, to_b;
                double more_a = a.comes + a.turns, more_b = b.comes + b.turns;
                for (const Supply &x : given) {
                    const uint32_t q = rank[x.at];
                    if (q >= a.from && q < a.to)
                        to_a.push_back(x), more_a += x.km3;
                    else
                        to_b.push_back(x), more_b += x.km3;
                }
                if (more_a + more_b < 0 || (more_a < 0 && more_b < 0)) {   // not both full, even with what one spills
                    if (more_a >= 0) {
                        levels[o.a] = float(o.pass_km), held += o.pass_km * a.area - a.ground;
                        to_b.push_back({o.into_b, more_a});
                        todo.push_back({o.b, std::move(to_b)});
                    } else if (more_b >= 0) {
                        levels[o.b] = float(o.pass_km), held += o.pass_km * b.area - b.ground;
                        to_a.push_back({o.into_a, more_b});
                        todo.push_back({o.a, std::move(to_a)});
                    } else {
                        todo.push_back({o.a, std::move(to_a)}), todo.push_back({o.b, std::move(to_b)});
                    }
                    continue;
                }
                comes += a.turns + b.turns, area = a.area + b.area, ground = a.ground + b.ground;
            }
            // One lake: it rises over its own texels until it loses what comes.
            uint32_t q = o.first;
            for (; q < o.first + o.count && comes + turns[texels[q]] >= 0; q++)
                comes += turns[texels[q]], area += g.area_km2[texels[q]], ground += g.area_km2[texels[q]] * double(h[texels[q]]);
            const double level = q < o.first + o.count ? double(h[texels[q]]) : o.parent != NONE ? hollows[o.parent].pass_km : double(h[texels[q - 1]]);
            if (area > 0)
                levels[k] = float(level), held += level * area - ground;
        }
        return held;
    };
    // Wetter air, more in the lakes: the wetness that holds what the world has.
    double dry = 1e-4, wet = 1e2;
    for (int it = 0; it < 32; it++) {
        const double mid = std::sqrt(dry * wet);
        (fill(mid) < want ? dry : wet) = mid;
    }
    out.wetness = dry;
    fill(dry);
    // Each hollow's lake lies over all in it, so the outermost's level is each texel's.
    for (std::size_t k = H; k-- > 0;)
        if (levels[k] == NO_POOL && hollows[k].parent != NONE)
            levels[k] = levels[hollows[k].parent];
    for (std::size_t t = 0; t < T; t++)
        if (const float l = levels[in[t]]; l > h[t]) {
            out.level_km[t] = l;
            out.share += g.area_km2[t] / sphere, out.held_km3 += (double(l) - h[t]) * g.area_km2[t];
        }
    return out;
}

Pools dissolve_hollows(const Grid &g, std::vector<float> &h, const std::vector<float> &rain, const std::vector<float> &loss, double water_km, double deep_km,
                       uint32_t seed)
{
    Pools p = pool_lakes(g, h, rain, loss, water_km);
    if (!(deep_km > 0) || !(p.wetness > 0))
        return p;
    // Where the ground gives first: joints and thin places, from hundreds of km
    // across to a few. The highest two fifths of the field; full depth where a
    // tenth of what could dry up runs off instead. All ours.
    constexpr double ACROSS = 8, GIVES = 0.6, WHOLLY = 0.95, FULL = 0.1;
    const std::vector<float> field = value_fbm(g.dir, seed ^ 0x6B617273u, ACROSS, 6);   // "kars"
    std::vector<float> sorted = field;
    std::sort(sorted.begin(), sorted.end());
    const double lo = sorted[std::size_t(GIVES * double(sorted.size() - 1))], hi = sorted[std::size_t(WHOLLY * double(sorted.size() - 1))];
    const std::vector<float> was = h;
    for (int pass = 0; pass < 2; pass++) {   // the lakes they hold dry the air, which slows them
        for (std::size_t t = 0; t < h.size(); t++) {
            const double damp = p.wetness * rain[t] / std::max(double(loss[t]), 1e-9), sheds = damp * damp / (1 + damp);
            h[t] = float(was[t] - deep_km * std::min(sheds / FULL, 1.0) * std::clamp((field[t] - lo) / std::max(hi - lo, 1e-9), 0.0, 1.0));
        }
        p = pool_lakes(g, h, rain, loss, water_km);
    }
    return p;
}

}   // namespace ecumene::rock
