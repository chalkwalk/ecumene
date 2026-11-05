// Detail tiles: see detail.hpp. Each tile is a periodic height field made by
// the process that shapes that material at small scales, and an albedo
// modulation that goes with it:
// - rock: self-affine relief, ridged, darker in its hollows;
// - soil: on an airless world a crater field at the saturation equilibrium
//   (cumulative N(>D) ~ 0.3 D^-2 per unit area, fresh craters a little bright), and
//   where there is air, wind ripples and dunes over a softer field;
// - ice: a sheet broken by cracks (Worley cell edges), bluer in the cracks;
// - plants: a canopy of crowns with dark gaps, in clumps and clearings.
// Heights are scaled to a typical slope for the material, so normals are in
// proportion whatever the tile's span.
#include "detail.hpp"

#include "png.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ecumene {

const char *const DETAIL_NAMES[DETAIL_TILES] = {"rock", "soil", "ice", "plants", "cloud"};

namespace {

constexpr double TAU = 6.283185307179586;

uint64_t mix64(uint64_t z)
{
    z += 0x9e3779b97f4a7c15ULL;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

class Rng {
  public:
    explicit Rng(uint64_t s) : s_(s) {}
    double uniform() { return double(mix64(s_++) >> 11) * (1.0 / 9007199254740992.0); }
    double uniform(double a, double b) { return a + (b - a) * uniform(); }

  private:
    uint64_t s_;
};

struct Field {
    int n;
    std::vector<double> v;
    explicit Field(int size) : n(size), v(std::size_t(size) * std::size_t(size), 0.0) {}
    double &at(int i, int j) { return v[std::size_t(((j % n) + n) % n) * std::size_t(n) + std::size_t(((i % n) + n) % n)]; }
    double at(int i, int j) const { return v[std::size_t(((j % n) + n) % n) * std::size_t(n) + std::size_t(((i % n) + n) % n)]; }
};

// Gradient noise with period L cells across the tile, at (x, y) in [0, 1).
double gnoise(uint64_t key, int L, double x, double y)
{
    const double u = x * L, w = y * L;
    const int i0 = int(std::floor(u)), j0 = int(std::floor(w));
    const double fx = u - i0, fy = w - j0;
    auto grad = [&](int i, int j, double dx, double dy) {
        const uint64_t h = mix64(key ^ (uint64_t(((i % L) + L) % L) * 0x9E3779B1ULL) ^ (uint64_t(((j % L) + L) % L) << 32));
        const double a = double(h >> 11) * (TAU / 9007199254740992.0);
        return std::cos(a) * dx + std::sin(a) * dy;
    };
    auto fade = [](double t) { return t * t * t * (t * (t * 6 - 15) + 10); };
    const double sx = fade(fx), sy = fade(fy);
    const double a = grad(i0, j0, fx, fy), b = grad(i0 + 1, j0, fx - 1, fy);
    const double c = grad(i0, j0 + 1, fx, fy - 1), d = grad(i0 + 1, j0 + 1, fx - 1, fy - 1);
    return 1.4 * (a + (b - a) * sx + (c - a) * sy + (a - b - c + d) * sx * sy);
}

// Octaves from period L0 doubling; amplitude gain^k.
double fbm(uint64_t key, int L0, int octaves, double gain, double x, double y, bool ridged = false)
{
    double s = 0, amp = 1;
    for (int k = 0; k < octaves; k++) {
        double v = gnoise(mix64(key + uint64_t(k)), L0 << k, x, y);
        if (ridged)
            v = 0.6 - std::abs(v);
        s += amp * v;
        amp *= gain;
    }
    return s;
}

// Worley distances (nearest, second nearest) on a periodic grid of L cells,
// one jittered point a cell.
void worley(uint64_t key, int L, double x, double y, double &f1, double &f2, uint64_t *id = nullptr)
{
    const double u = x * L, w = y * L;
    const int ci = int(std::floor(u)), cj = int(std::floor(w));
    f1 = f2 = 1e9;
    for (int dj = -2; dj <= 2; dj++)
        for (int di = -2; di <= 2; di++) {
            const int i = ci + di, j = cj + dj;
            const uint64_t h = mix64(key ^ (uint64_t(((i % L) + L) % L) * 0x85EBCA77ULL) ^ (uint64_t(((j % L) + L) % L) << 33));
            const double px = i + double(h & 0xFFFF) / 65536.0, py = j + double((h >> 16) & 0xFFFF) / 65536.0;
            const double d = std::hypot(px - u, py - w);
            if (d < f1) {
                f2 = f1, f1 = d;
                if (id)
                    *id = h;
            } else if (d < f2) {
                f2 = d;
            }
        }
}

double smooth01(double t)
{
    t = std::clamp(t, 0.0, 1.0);
    return t * t * (3 - 2 * t);
}

// Scales a height field (in tile units) to an RMS slope, and writes normals.
void finish(Field &h, double rms_slope, std::vector<float> &normal)
{
    const int n = h.n;
    const double px = 1.0 / n;
    double ss = 0;
    for (int j = 0; j < n; j++)
        for (int i = 0; i < n; i++) {
            const double gx = (h.at(i + 1, j) - h.at(i - 1, j)) / (2 * px), gy = (h.at(i, j + 1) - h.at(i, j - 1)) / (2 * px);
            ss += gx * gx + gy * gy;
        }
    const double k = rms_slope / std::max(std::sqrt(ss / (double(n) * n)), 1e-12);
    normal.assign(std::size_t(n) * std::size_t(n) * 3, 0.0f);
    for (int j = 0; j < n; j++)
        for (int i = 0; i < n; i++) {
            const double gx = k * (h.at(i + 1, j) - h.at(i - 1, j)) / (2 * px);
            const double gy = k * (h.at(i, j + 1) - h.at(i, j - 1)) / (2 * px);
            const double l = std::sqrt(gx * gx + gy * gy + 1);
            const std::size_t t = (std::size_t(j) * std::size_t(n) + std::size_t(i)) * 3;
            normal[t] = float(-gx / l), normal[t + 1] = float(-gy / l), normal[t + 2] = float(1 / l);
        }
}

// A modulation (rgb factor, roughness factor) a texel, its mean brought to 1,
// written at half (0.5 = no change).
void finish_albedo(std::vector<double> &m, int n, std::vector<float> &out)
{
    double mean[4] = {0, 0, 0, 0};
    const std::size_t px = std::size_t(n) * std::size_t(n);
    for (std::size_t t = 0; t < px; t++)
        for (int c = 0; c < 4; c++)
            mean[c] += m[t * 4 + std::size_t(c)];
    out.assign(px * 4, 0.5f);
    for (std::size_t t = 0; t < px; t++)
        for (int c = 0; c < 4; c++)
            out[t * 4 + std::size_t(c)] = float(std::clamp(0.5 * m[t * 4 + std::size_t(c)] * double(px) / std::max(mean[c], 1e-9), 0.0, 1.0));
}

// Blurred copy (box, radius r texels, periodic), for hollows and ridges.
Field blur(const Field &f, int r)
{
    Field a(f.n), b(f.n);
    const int n = f.n;
    for (int j = 0; j < n; j++)
        for (int i = 0; i < n; i++) {
            double s = 0;
            for (int k = -r; k <= r; k++)
                s += f.at(i + k, j);
            a.at(i, j) = s / (2 * r + 1);
        }
    for (int j = 0; j < n; j++)
        for (int i = 0; i < n; i++) {
            double s = 0;
            for (int k = -r; k <= r; k++)
                s += a.at(i, j + k);
            b.at(i, j) = s / (2 * r + 1);
        }
    return b;
}

double num(const World &w, const char *key, double fallback)
{
    auto it = w.numbers.find(key);
    return it == w.numbers.end() ? fallback : it->second;
}

}   // namespace

DetailTiles make_detail_tiles(const World &world, double base_texel_km, int size)
{
    DetailTiles t;
    t.size = size;
    t.tile_km = std::exp2(std::round(std::log2(4 * base_texel_km)));
    const int n = size;
    const uint64_t seed = mix64(0x64657461696cULL ^ (uint64_t(world.seed) << 20));
    const double bar = num(world, "composition.atmosphere_bar", 0);
    const double water = num(world, "composition.water", 0);
    // How much the air works the ground: wind from a few millibar, rain with water.
    const double wind = smooth01((std::log10(std::max(bar, 1e-9)) + 3.0) / 1.5);   // 0 below 1 mbar, 1 from ~30 mbar
    const double craters = 1.0 / (1.0 + 40.0 * bar + 4.0 * water);
    const std::size_t px = std::size_t(n) * std::size_t(n);
    auto xy = [n](int i, int j, double &x, double &y) { x = (i + 0.5) / n, y = (j + 0.5) / n; };

    // Rock: ridged self-affine relief, crags darker in their hollows.
    {
        Field h(n);
        std::vector<double> m(px * 4);
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++) {
                double x, y;
                xy(i, j, x, y);
                h.at(i, j) = 0.6 * fbm(seed + 11, 4, 7, 0.55, x, y, true) + 0.4 * fbm(seed + 12, 8, 6, 0.6, x, y);
            }
        Field low = blur(h, 4);
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++) {
                double x, y;
                xy(i, j, x, y);
                const double cavity = std::clamp((h.at(i, j) - low.at(i, j)) * 6.0, -0.5, 0.5);
                const double tone = 1.0 + 0.3 * fbm(seed + 13, 6, 5, 0.6, x, y) + 0.5 * cavity;
                const double warm = 0.05 * fbm(seed + 14, 3, 4, 0.5, x, y);
                const std::size_t k = (std::size_t(j) * std::size_t(n) + std::size_t(i)) * 4;
                m[k] = std::max(tone * (1 + warm), 0.05), m[k + 1] = std::max(tone, 0.05), m[k + 2] = std::max(tone * (1 - warm), 0.05);
                m[k + 3] = 1.0 - 0.3 * cavity;
            }
        finish(h, 0.6, t.normal[0]);
        finish_albedo(m, n, t.albedo[0]);
    }

    // Soil, regolith, sand.
    {
        Field h(n);
        std::vector<double> m(px * 4, 1.0);
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++) {
                double x, y;
                xy(i, j, x, y);
                h.at(i, j) = 0.02 * fbm(seed + 21, 8, 6, 0.5, x, y);
            }
        std::vector<double> bright(px, 0.0);
        if (craters > 0.05) {
            // Craters from 4 texels to a quarter of the tile, cumulative D^-2.
            Rng rng(seed + 22);
            const double dmin = 4.0 / n, dmax = 0.25;
            const int count = int(0.3 * (1 / (dmin * dmin) - 1 / (dmax * dmax)) * craters);
            for (int c = 0; c < count; c++) {
                const double u = rng.uniform();
                const double D = 1.0 / std::sqrt(1 / (dmin * dmin) - u * (1 / (dmin * dmin) - 1 / (dmax * dmax)));
                const double cx = rng.uniform(), cy = rng.uniform();
                const double age = rng.uniform();
                const double depth = 0.2 * D * (1 - 0.85 * std::pow(age, 0.5));
                const double rim = 0.04 * D * (1 - 0.9 * age);
                const double R = 0.5 * D, reach = 2.5 * R;
                const int i0 = int(std::floor((cx - reach) * n)), i1 = int(std::ceil((cx + reach) * n));
                const int j0 = int(std::floor((cy - reach) * n)), j1 = int(std::ceil((cy + reach) * n));
                const bool fresh = age < 0.08;
                for (int j = j0; j <= j1; j++)
                    for (int i = i0; i <= i1; i++) {
                        const double r = std::hypot((i + 0.5) / n - cx, (j + 0.5) / n - cy) / R;
                        if (r > 2.5)
                            continue;
                        double &hv = h.at(i, j);
                        if (r < 1) {
                            // The bowl replaces what was there, as a later impact does.
                            const double bowl = depth * (r * r - 1) + rim;
                            hv = hv + (bowl - hv) * smooth01((1 - r) / 0.3) * (1 - 0.6 * age);
                        } else {
                            hv += rim * std::pow(r, -3.0) * smooth01((2.5 - r) / 0.5);
                        }
                        if (fresh)
                            bright[std::size_t(((j % n) + n) % n) * std::size_t(n) + std::size_t(((i % n) + n) % n)] +=
                                0.22 * std::pow(std::max(r, 0.8), -2.0) * smooth01((2.5 - r) / 1.2);
                    }
            }
        }
        if (wind > 0) {
            // Two trains of ripples and dunes (integer wave vectors keep the
            // tile periodic): asymmetric, a gentle stoss and a steep lee.
            for (int j = 0; j < n; j++)
                for (int i = 0; i < n; i++) {
                    double x, y;
                    xy(i, j, x, y);
                    const double warp = 0.08 * fbm(seed + 23, 3, 3, 0.5, x, y);
                    double s = 0;
                    const int kx[2] = {7, 29}, ky[2] = {3, 11};
                    const double amp[2] = {1.0, 0.18};
                    for (int q = 0; q < 2; q++) {
                        double ph = (kx[q] * x + ky[q] * y + warp * (q ? 3 : 1));
                        ph -= std::floor(ph);
                        const double saw = ph < 0.75 ? ph / 0.75 : (1 - ph) / 0.25;   // stoss, then lee
                        s += amp[q] * saw * saw * (3 - 2 * saw) / (kx[q] + ky[q]);
                    }
                    const double field = smooth01(0.5 + fbm(seed + 24, 2, 3, 0.5, x, y));   // dune fields and flats
                    h.at(i, j) += wind * (1 - water) * 0.25 * s * (0.3 + 0.7 * field);
                }
        }
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++) {
                double x, y;
                xy(i, j, x, y);
                const std::size_t q = std::size_t(j) * std::size_t(n) + std::size_t(i), k = q * 4;
                const double tone = 1.0 + 0.25 * fbm(seed + 25, 4, 5, 0.6, x, y) + std::min(bright[q], 0.35) * craters;
                const double ox = 0.06 * fbm(seed + 26, 3, 4, 0.5, x, y);
                m[k] = tone * (1 + ox), m[k + 1] = tone, m[k + 2] = tone * (1 - ox), m[k + 3] = 1.0;
            }
        finish(h, 0.15 + 0.1 * craters, t.normal[1]);
        finish_albedo(m, n, t.albedo[1]);
    }

    // Ice: a sheet broken by cracks, with gentle swells; cracks bluer, rougher.
    {
        Field h(n);
        std::vector<double> m(px * 4);
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++) {
                double x, y;
                xy(i, j, x, y);
                double f1, f2, g1, g2;
                worley(seed + 31, 6, x, y, f1, f2);
                worley(seed + 32, 24, x, y, g1, g2);
                const double crack = std::exp(-std::pow((f2 - f1) / 0.05, 2)), fine = std::exp(-std::pow((g2 - g1) / 0.08, 2));
                h.at(i, j) = 0.03 * fbm(seed + 33, 3, 5, 0.5, x, y) - 0.012 * crack - 0.003 * fine;
                const double c = std::max(crack, 0.5 * fine);
                const std::size_t k = (std::size_t(j) * std::size_t(n) + std::size_t(i)) * 4;
                const double tone = 1.0 + 0.05 * fbm(seed + 34, 5, 4, 0.5, x, y) - 0.25 * c;
                m[k] = tone * (1 - 0.12 * c), m[k + 1] = tone * (1 - 0.04 * c), m[k + 2] = tone * (1 + 0.06 * c);
                m[k + 3] = 1.0 + 0.6 * c;
            }
        finish(h, 0.15, t.normal[2]);
        finish_albedo(m, n, t.albedo[2]);
    }

    // Plants: crowns in clumps, dark gaps, clearings.
    {
        Field h(n);
        std::vector<double> m(px * 4);
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++) {
                double x, y;
                xy(i, j, x, y);
                double f1, f2;
                uint64_t id = 0;
                worley(seed + 41, 96, x, y, f1, f2, &id);
                const double crown = std::sqrt(std::max(1 - std::pow(f1 / 0.62, 2), 0.0));
                const double clump = smooth01(0.55 + 1.2 * fbm(seed + 42, 4, 5, 0.55, x, y));   // stands and clearings
                h.at(i, j) = clump * (0.004 * crown) + 0.01 * fbm(seed + 43, 4, 4, 0.5, x, y);
                const double hue = double(id & 0xFF) / 255.0 - 0.5;
                const double lit = clump * (0.55 + 0.6 * crown) + (1 - clump) * (1.25 + 0.1 * hue);   // gaps in shade, clearings paler
                const std::size_t k = (std::size_t(j) * std::size_t(n) + std::size_t(i)) * 4;
                m[k] = lit * (1 + 0.15 * hue + 0.2 * (1 - clump)), m[k + 1] = lit, m[k + 2] = lit * (1 - 0.15 * hue);
                m[k + 3] = 1.0;
            }
        finish(h, 0.3, t.normal[3]);
        finish_albedo(m, n, t.albedo[3]);
    }

    // Cloud: cumulus cells in rows and clumps, billowing (Worley cells at two
    // scales over a warped field), as a density that erodes the cover's thin
    // parts and leaves thick cloud whole; its tops bulge where it is dense.
    {
        Field h(n);
        std::vector<double> m(px * 4);
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++) {
                double x, y;
                xy(i, j, x, y);
                const double wx = x + 0.04 * fbm(seed + 51, 4, 3, 0.5, x, y), wy = y + 0.04 * fbm(seed + 52, 4, 3, 0.5, x, y);
                double f1, f2, g1, g2;
                worley(seed + 53, 12, wx - std::floor(wx), wy - std::floor(wy), f1, f2);
                worley(seed + 54, 40, wx - std::floor(wx), wy - std::floor(wy), g1, g2);
                const double cells = 0.65 * std::max(1 - f1 / 0.8, 0.0) + 0.35 * std::max(1 - g1 / 0.8, 0.0);
                const double dens = std::clamp(0.15 + 0.85 * cells + 0.25 * fbm(seed + 55, 6, 5, 0.55, x, y), 0.02, 1.5);
                h.at(i, j) = dens;
                const std::size_t k = (std::size_t(j) * std::size_t(n) + std::size_t(i)) * 4;
                m[k] = m[k + 1] = m[k + 2] = dens, m[k + 3] = 1.0;
            }
        finish(h, 0.6, t.normal[4]);
        finish_albedo(m, n, t.albedo[4]);
    }
    return t;
}

void write_detail_tiles(const DetailTiles &tiles, const std::string &prefix, const std::string &sep,
                        std::vector<std::string> &files)
{
    const std::size_t px = std::size_t(tiles.size) * std::size_t(tiles.size);
    auto byte = [](double v) { return uint8_t(std::lround(std::clamp(v, 0.0, 1.0) * 255.0)); };
    for (int m = 0; m < DETAIL_TILES; m++) {
        const std::string stem = prefix + "detail" + sep + DETAIL_NAMES[m] + sep;
        std::vector<uint8_t> a(px * 4), nrm(px * 3);
        for (std::size_t t = 0; t < px * 4; t++)
            a[t] = byte(tiles.albedo[std::size_t(m)][t]);
        for (std::size_t t = 0; t < px * 3; t++)
            nrm[t] = byte(0.5 + 0.5 * tiles.normal[std::size_t(m)][t]);
        files.push_back(stem + "albedo.png");
        write_png8(files.back(), tiles.size, tiles.size, 4, a);
        files.push_back(stem + "normal.png");
        write_png8(files.back(), tiles.size, tiles.size, 3, nrm);
    }
}

}   // namespace ecumene
