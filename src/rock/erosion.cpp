#include "rock/erosion.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <queue>

#include "core/cube.hpp"

namespace ecumene::rock {

namespace {

constexpr int PASSES = 6;
constexpr double INCISION = 0.12;     // per pass, for strength 1: F = K sqrt(A) / distance
constexpr double CREEP = 0.12;         // per pass: the share of the way to the neighbours' mean
constexpr double RIVER_AREA_KM2 = 4e4; // wet catchment where a river shows

double smooth01(double x)
{
    x = std::clamp(x, 0.0, 1.0);
    return x * x * (3 - 2 * x);
}

// Rain by latitude, as rock_surface.comp lays it out (without the moisture).
double belts(double lat_deg, double H)
{
    double storms = 0.6 * (1 - smooth01((1.57 * H - 80) / 10));
    double a = std::abs(lat_deg);
    return 0.2 + 0.85 * std::exp(-std::pow(lat_deg / (0.43 * H), 2)) +
           storms * std::exp(-std::pow((a - 1.57 * H) / (0.47 * H), 2));
}

std::size_t texel_at(const Vec3 &d, int n)
{
    FacePoint p = cube_face_point(d);
    int i = std::clamp(int((p.a * 0.5 + 0.5) * n), 0, n - 1), j = std::clamp(int((p.b * 0.5 + 0.5) * n), 0, n - 1);
    return (std::size_t(p.face) * std::size_t(n) + std::size_t(j)) * std::size_t(n) + std::size_t(i);
}

}   // namespace

std::vector<float> erode(std::vector<float> &h, const std::vector<float> &moisture, const ErosionInput &in)
{
    const int n = in.n;
    const std::size_t texels = std::size_t(6) * std::size_t(n) * std::size_t(n);
    std::vector<float> river(texels, 0.0f);
    if (in.strength <= 0)
        return river;
    const std::vector<float> start = h;

    // Each texel's direction, area (km2) and eight neighbours (through the
    // next face past an edge).
    std::vector<Vec3> dir(texels);
    std::vector<float> area(texels), rain(texels);
    std::vector<uint32_t> nb(texels * 8);
    const double R = in.radius_km;
    for (int f = 0, t = 0; f < 6; f++)
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++, t++) {
                dir[std::size_t(t)] = cube_texel_direction(f, i, j, n);
                area[std::size_t(t)] = float(cube_texel_solid_angle(i, j, n) * R * R);
                double lat = latitude(dir[std::size_t(t)]) * 180 / M_PI;
                rain[std::size_t(t)] = float(belts(lat, in.hadley_deg) * (0.5 + 0.5 * moisture[std::size_t(t)]));
                int k = 0;
                for (int b = -1; b <= 1; b++)
                    for (int a = -1; a <= 1; a++) {
                        if (a == 0 && b == 0)
                            continue;
                        int x = i + a, y = j + b;
                        std::size_t u;
                        if (x >= 0 && x < n && y >= 0 && y < n)
                            u = (std::size_t(f) * std::size_t(n) + std::size_t(y)) * std::size_t(n) + std::size_t(x);
                        else
                            u = texel_at(cube_texel_direction(f, x, y, n), n);
                        nb[std::size_t(t) * 8 + std::size_t(k++)] = uint32_t(u);
                    }
            }
    auto distance = [&](std::size_t a, std::size_t b) {
        double c = std::clamp(dir[a].x * dir[b].x + dir[a].y * dir[b].y + dir[a].z * dir[b].z, -1.0, 1.0);
        return std::max(std::acos(c) * R, 1e-6);
    };

    const float sea = float(in.sea_km);
    std::vector<uint32_t> receiver(texels), order;
    std::vector<uint8_t> seen(texels);
    std::vector<float> fill(texels), catchment(texels);
    order.reserve(texels);
    using Entry = std::pair<float, uint32_t>;
    for (int pass = 0; pass < PASSES; pass++) {
        // The drainage tree: from every shore texel (or the lowest point,
        // with no sea), always the lowest open texel next; a texel drains to
        // the one that reached it. `fill` is its lake's level.
        std::fill(seen.begin(), seen.end(), 0);
        order.clear();
        std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> front;
        for (std::size_t t = 0; t < texels; t++)
            if (h[t] < sea) {
                seen[t] = 1;
                receiver[t] = uint32_t(t);
                fill[t] = h[t];
                order.push_back(uint32_t(t));
            }
        if (order.empty()) {
            std::size_t low = std::size_t(std::min_element(h.begin(), h.end()) - h.begin());
            seen[low] = 1;
            receiver[low] = uint32_t(low);
            fill[low] = h[low];
            order.push_back(uint32_t(low));
        }
        for (uint32_t t : order)   // the shore: land next to the outlets
            for (int k = 0; k < 8; k++) {
                uint32_t u = nb[std::size_t(t) * 8 + std::size_t(k)];
                if (!seen[u]) {
                    seen[u] = 1;
                    receiver[u] = t;
                    fill[u] = std::max(h[u], fill[t]);
                    front.push({fill[u], u});
                }
            }
        while (!front.empty()) {
            uint32_t t = front.top().second;
            front.pop();
            order.push_back(t);
            for (int k = 0; k < 8; k++) {
                uint32_t u = nb[std::size_t(t) * 8 + std::size_t(k)];
                if (!seen[u]) {
                    seen[u] = 1;
                    receiver[u] = t;
                    fill[u] = std::max(h[u], fill[t] + 1e-6f);
                    front.push({fill[u], u});
                }
            }
        }

        // The rain gathered: each texel's wet catchment, upstream first.
        for (std::size_t t = 0; t < texels; t++)
            catchment[t] = area[t] * rain[t];
        for (std::size_t k = order.size(); k-- > 0;) {
            uint32_t t = order[k];
            if (receiver[t] != t)
                catchment[receiver[t]] += catchment[t];
        }

        // Cut, downstream first, so each texel sees its receiver's new
        // height: h' = (h + F h_r) / (1 + F). Not below the sea, and not in
        // a lake (there the water stands; the receiver is higher).
        const double K = INCISION * in.strength;
        for (uint32_t t : order) {
            uint32_t r = receiver[t];
            if (r == t || h[t] <= sea || h[t] <= h[r])
                continue;
            double F = K * std::sqrt(double(catchment[t])) / distance(t, r);
            h[t] = float(std::max((h[t] + F * h[r]) / (1 + F), double(sea)));
        }

        // Creep: the land relaxes a little toward its neighbours.
        std::vector<float> was = h;
        for (std::size_t t = 0; t < texels; t++) {
            if (was[t] <= sea)
                continue;
            double m = 0;
            for (int k = 0; k < 8; k++)
                m += was[nb[t * 8 + std::size_t(k)]];
            h[t] = float(std::max(double(was[t]) + CREEP * in.strength * (m / 8 - was[t]), double(sea)));
        }
    }

    if (std::getenv("ECUMENE_ROCK_DEBUG")) {
        double removed = 0, worst = 0, cmax = 0;
        for (std::size_t t = 0; t < texels; t++) {
            removed += double(start[t] - h[t]) * area[t];
            worst = std::max(worst, double(start[t] - h[t]));
            cmax = std::max(cmax, double(catchment[t]));
        }
        std::fprintf(stderr, "rock: erosion removed %.3g km3, deepest cut %.2f km, largest catchment %.3g km2\n",
                     removed, worst, cmax);
    }

    // Rivers where enough rain gathers, on land.
    for (std::size_t t = 0; t < texels; t++)
        if (h[t] > sea)
            river[t] = float(smooth01(std::log10(double(catchment[t]) / RIVER_AREA_KM2) / 1.2 + 0.4));
    return river;
}

}   // namespace ecumene::rock
