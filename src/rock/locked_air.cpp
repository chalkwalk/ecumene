#include "rock/locked_air.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>

namespace ecumene::rock {

namespace {
constexpr double PI = 3.14159265358979323846;
constexpr int ROWS = 90;                 // of latitude
constexpr double DRAG_DAYS = 3;          // the wind aloft is slowed, and its heat lost to space, over some days
constexpr double NOON_W = 250;           // W/m2 left to lift air under Earth's sunlight, after what is turned back and radiated
constexpr double STABLE_K = 30;          // how much warmer air must grow to rise through the layers over it
constexpr double ALOFT = 0.2;            // the share of the air that the outflow fills
constexpr double FASTEST = 40;           // m/s: beyond this the waves break, and a linear answer means nothing (ours)
constexpr double RAIN = 0.48, DRIZZLE = 0.15;   // the world's mean rain, and what falls even where air sinks (rock_surface.comp's scale; ours)
using Complex = std::complex<double>;
}   // namespace

double wave_reach(double radius_km, double rotation_h)
{
    return std::sqrt(WAVE_M_S * rotation_h * 3600 / (4 * PI * radius_km * 1000));
}

double spin_rules(double wave)
{
    const double x = std::clamp((wave - 0.6) / 0.6, 0.0, 1.0);
    return 1 - x * x * (3 - 2 * x);
}

LockedAir locked_air(const LockedAirInput &in, int n)
{
    // Linear shallow water on the sphere, damped, heated as the sun stands: cos(lat) max(cos(lon), 0),
    // whose waves round a circle of latitude are 1/pi, 1/2, and 2 / pi (4k^2 - 1). Each wave is its own system
    // in latitude: the eastward wind u and height p at the rows' middles, the northward wind v at their edges.
    //   e u - f v + i m p / (R cos) = 0,  e v + f u + p' / R = 0,  e p + c^2 div = c^2 D (heat - its mean)
    const double R = in.radius_km * 1000, e = 1 / (DRAG_DAYS * 86400), c2 = WAVE_M_S * WAVE_M_S, spin = 4 * PI / (in.rotation_h * 3600);
    const double air = std::max(in.bar, 0.1) * 1e4 * ALOFT;   // kg/m2
    const double D = NOON_W * in.insolation / (1004 * STABLE_K * air);   // 1/s
    constexpr int WAVES = 5;
    constexpr int M[WAVES] = {0, 1, 2, 4, 6};
    constexpr double HEAT[WAVES] = {1 / PI, 0.5, 2 / (3 * PI), -2 / (15 * PI), 2 / (35 * PI)};
    constexpr int SIZE = 3 * ROWS, BAND = 4;   // ordered p0 u0 v0 p1 u1 v1 ...; v at the row's northern edge
    std::array<std::vector<Complex>, WAVES> answer;
    const double step = PI / ROWS;
    const auto middle = [&](int j) { return -PI / 2 + (j + 0.5) * step; };
    for (int w = 0; w < WAVES; w++) {
        std::vector<Complex> a(std::size_t(SIZE) * SIZE, 0.0), b(SIZE, 0.0);
        const auto at = [&](int r, int c) -> Complex & { return a[std::size_t(r) * SIZE + std::size_t(c)]; };
        for (int j = 0; j < ROWS; j++) {
            const double lat = middle(j), cl = std::cos(lat), north = lat + step / 2, south = lat - step / 2;
            const int p = 3 * j, u = p + 1, v = p + 2;
            const Complex along(0, M[w] / (R * cl));
            // The air there is.
            at(p, p) = e, at(p, u) = c2 * along;
            if (j + 1 < ROWS)
                at(p, v) = c2 * std::cos(north) / (R * cl * step);
            if (j > 0)
                at(p, v - 3) = -c2 * std::cos(south) / (R * cl * step);
            b[std::size_t(p)] = c2 * D * (HEAT[w] * cl - (w == 0 ? 0.25 : 0.0));
            // Eastward: v from the edges either side.
            at(u, u) = e, at(u, p) = along;
            const double f = spin * std::sin(lat);
            if (j + 1 < ROWS)
                at(u, v) = -f / 2;
            if (j > 0)
                at(u, v - 3) = -f / 2;
            // Northward, at the edge; none over the pole.
            at(v, v) = e;
            if (j + 1 < ROWS) {
                const double fe = spin * std::sin(north);
                at(v, u) = fe / 2, at(v, u + 3) = fe / 2;
                at(v, p) = -1 / (R * step), at(v, p + 3) = 1 / (R * step);
            }
        }
        for (int k = 0; k < SIZE; k++) {   // Gauss, the largest pivot within the band
            int best = k;
            for (int r = k + 1; r <= std::min(SIZE - 1, k + BAND); r++)
                if (std::abs(at(r, k)) > std::abs(at(best, k)))
                    best = r;
            const int last = std::min(SIZE - 1, k + 3 * BAND);
            if (best != k) {
                for (int c = k; c <= last; c++)
                    std::swap(at(k, c), at(best, c));
                std::swap(b[std::size_t(k)], b[std::size_t(best)]);
            }
            for (int r = k + 1; r <= std::min(SIZE - 1, k + BAND); r++) {
                const Complex by = at(r, k) / at(k, k);
                if (by == 0.0)
                    continue;
                for (int c = k; c <= last; c++)
                    at(r, c) -= by * at(k, c);
                b[std::size_t(r)] -= by * b[std::size_t(k)];
            }
        }
        for (int k = SIZE - 1; k >= 0; k--) {
            for (int c = k + 1; c <= std::min(SIZE - 1, k + 3 * BAND); c++)
                b[std::size_t(k)] -= at(k, c) * b[std::size_t(c)];
            b[std::size_t(k)] /= at(k, k);
        }
        answer[std::size_t(w)] = std::move(b);
    }
    LockedAir out;
    out.n = n, out.rise_per_day = D * 86400;
    out.aloft.resize(std::size_t(6) * std::size_t(n) * std::size_t(n) * 4);
    std::size_t t = 0;
    for (int face = 0; face < 6; face++)
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++, t += 4) {
                const Vec3 d = cube_texel_direction(face, i, j, n);
                const double lat = std::asin(std::clamp(d.y, -1.0, 1.0)), lon = std::atan2(-d.z, d.x);
                const double row = std::clamp((lat + PI / 2) / step - 0.5, 0.0, ROWS - 1.001);
                const int k = int(row);
                const double x = row - k, edge = (lat + PI / 2) / step - 1;   // v's rows
                const int ke = std::clamp(int(std::floor(edge)), 0, ROWS - 2);
                const double xe = std::clamp(edge - ke, 0.0, 1.0);
                double east = 0, north = 0, height = 0;
                for (int w = 0; w < WAVES; w++) {
                    const auto &s = answer[std::size_t(w)];
                    const Complex turn = std::polar(1.0, M[w] * lon);
                    const auto get = [&](int r, int what) { return s[std::size_t(3 * r + what)]; };
                    height += std::real(turn * (get(k, 0) * (1 - x) + get(k + 1, 0) * x));
                    east += std::real(turn * (get(k, 1) * (1 - x) + get(k + 1, 1) * x));
                    north += std::real(turn * (get(ke, 2) * (1 - xe) + get(ke + 1, 2) * xe));
                }
                const double level = std::max(std::hypot(d.x, d.z), 1e-6);
                const Vec3 e_{d.z / level, 0, -d.x / level};
                const Vec3 n_{d.y * e_.z - d.z * e_.y, d.z * e_.x - d.x * e_.z, d.x * e_.y - d.y * e_.x};
                const double speed = std::hypot(east, north);
                const double held = 1 / std::sqrt(1 + speed * speed / (FASTEST * FASTEST));
                out.aloft[t] = float(held * (east * e_.x + north * n_.x));
                out.aloft[t + 1] = float(held * (east * e_.y + north * n_.y));
                out.aloft[t + 2] = float(held * (east * e_.z + north * n_.z));
                out.aloft[t + 3] = float(std::max(d.x, 0.0) - 0.25 - e * height / (c2 * D));
                out.fastest_ms = std::max(out.fastest_ms, held * speed);
            }
    // Rain is what the sunlight evaporates and what the winds gather, both here as shares of noon's heat: most where
    // air rises, next to none by night. The sunlight sets how much falls in all, the spin where.
    const std::size_t cells = out.aloft.size() / 4;
    out.rain.resize(cells);
    double sum = 0, all = 0;
    for (t = 0; t < cells; t++) {
        const double a = cube_texel_solid_angle(int(t % std::size_t(n)), int(t / std::size_t(n) % std::size_t(n)), n);
        const double lit = std::max(cube_texel_direction(int(t / (std::size_t(n) * n)), int(t % std::size_t(n)), int(t / std::size_t(n) % std::size_t(n)), n).x, 0.0);
        out.rain[t] = float(std::max(lit + out.aloft[t * 4 + 3], 0.0));
        sum += a * out.rain[t], all += a;
    }
    for (float &r : out.rain)
        r = float(DRIZZLE + (RAIN - DRIZZLE) * r * all / sum);
    return out;
}

}   // namespace ecumene::rock
