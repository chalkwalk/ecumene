// Detail tiles: see detail.hpp. Each tile is a periodic, scale-invariant
// height field made by the process that shapes that material across orbital to
// horizon scales, and an albedo/roughness modulation that goes with it:
// - rock: ridged self-affine relief with warped strata/fractures, darker in hollows;
// - strata: beds of harder and softer rock, cut into terraces that follow the
//   ground's contours, each bed its own shade, gullies across them;
// - soil: airless crater field at saturation equilibrium (N(>D) ~ 0.3 D^-2), or
//   under air, domain-warped desert dune ergs, deflation flats and wadi grain;
// - ice: airless warped tectonic fractures (cryo-shells), or under air,
//   wind-scoured sastrugi, soft snowdrifts and subtle warped crevasses;
// - grass: low-relief rolling plains, dendritic moisture swales, ecological mottling;
// - forest: multi-octave fractal canopy stands, wooded ridges and clearings;
// - water: multi-scale directional ocean swell and capillary chop with wind-gust
//   roughness patches (neutral albedo, gentle normal breakup for sun glint);
// - cloud: cumulus cells and wisps eroding thin cover and bulging dense tops.
// Heights are scaled to a typical slope for the material, so normals are in
// proportion whatever the tile's span.
#include "detail.hpp"

#include "bake.hpp"
#include "derive.hpp"
#include "png.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ecumene {

const char *const DETAIL_NAMES[DETAIL_TILES] = {"rock", "soil", "ice", "grass", "forest", "water", "cloud", "strata"};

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

DetailTiles make_detail_tiles(const World &world, double base_texel_km, int size, DetailSurface surface)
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
    // The soil's dunes: full on a dry world (Mars 1, the desert catalogue world 0.91), gentler
    // where seas and rain hold the ground (Earth 0.45: its soil is deserts and fields).
    const double arid = 0.35 + 0.65 / (1.0 + 2.0 * water);
    const std::size_t px = std::size_t(n) * std::size_t(n);
    auto xy = [n](int i, int j, double &x, double &y) { x = (i + 0.5) / n, y = (j + 0.5) / n; };

    // Gas/ice giants and opaque cloud-deck worlds (Venus, Titan): sheared,
    // wispy convective cloud filaments (slot 0) and calm silky haze streaks
    // (slot 1), scaled by clarity (1 - haze), turbulence, and detail.
    const bool cloud_tops = surface == DetailSurface::Auto
                                ? is_giant(world) || surface_visibility(world).visible < 0.05
                                : surface == DetailSurface::CloudTops;
    if (cloud_tops) {
        const auto knobs = giant_description(world).values;   // the file's, else derived
        auto knob = [&](const char *k, double fallback) {
            auto it = knobs.find(k);
            return it == knobs.end() ? fallback : it->second;
        };
        const double haze = std::clamp(knob("haze", 0.2), 0.0, 0.9);
        const double turb = std::clamp(knob("turbulence", 0.75), 0.0, 1.0);
        const double det = std::clamp(knob("detail", 0.6), 0.0, 1.0);
        const double clarity = 1.0 - 0.72 * haze;
        auto make_band_tile = [&](int slot, uint64_t s, double stretch_y, double warp_amp, double amp_albedo,
                                  double slope) {
            Field h(n);
            std::vector<double> m(px * 4, 1.0);
            for (int j = 0; j < n; j++)
                for (int i = 0; i < n; i++) {
                    double x, y;
                    xy(i, j, x, y);
                    const double wx = x + warp_amp * fbm(s + 1, 3, 4, 0.55, x, y);
                    const double wy = y + warp_amp * 0.45 * fbm(s + 2, 3, 4, 0.55, x, y);
                    const double ux = wx - std::floor(wx);
                    const double uy = (wy * stretch_y) - std::floor(wy * stretch_y);
                    const double wisp = fbm(s + 3, 4, 6, 0.55, ux, uy);
                    const double puff = fbm(s + 4, 9, 5, 0.58, ux, wy - std::floor(wy));
                    const double fine = fbm(s + 5, 18, 4, 0.55, ux, uy);
                    const double v = 0.52 * wisp + 0.30 * puff + 0.18 * fine;
                    h.at(i, j) = v;
                    const double tone = std::max(1.0 + amp_albedo * v, 0.2);
                    const std::size_t k = (std::size_t(j) * std::size_t(n) + std::size_t(i)) * 4;
                    m[k] = tone, m[k + 1] = tone, m[k + 2] = tone;
                    m[k + 3] = std::clamp(1.0 - 0.10 * v, 0.75, 1.25);
                }
            finish(h, slope, t.normal[std::size_t(slot)]);
            finish_albedo(m, n, t.albedo[std::size_t(slot)]);
        };
        make_band_tile(0, seed + 101, 3.0, 0.06 + 0.08 * turb, clarity * (0.22 + 0.48 * det),
                       clarity * (0.08 + 0.24 * turb));
        make_band_tile(1, seed + 202, 4.0, 0.03 + 0.03 * turb, clarity * (0.10 + 0.18 * det),
                       clarity * 0.07);
        for (int s = 2; s < DETAIL_TILES; s++) {
            t.albedo[std::size_t(s)].assign(px * 4, 0.5f);
            t.normal[std::size_t(s)].resize(px * 3);
            for (std::size_t k = 0; k < px; k++) {
                t.normal[std::size_t(s)][k * 3 + 0] = 0.0f;
                t.normal[std::size_t(s)][k * 3 + 1] = 0.0f;
                t.normal[std::size_t(s)][k * 3 + 2] = 1.0f;
            }
        }
        return t;
    }

    // Rock (0): ridged self-affine relief with warped fracture/strata bands,
    // crags darker in their hollows.
    {
        Field h(n);
        std::vector<double> m(px * 4);
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++) {
                double x, y;
                xy(i, j, x, y);
                const double wx = x + 0.05 * fbm(seed + 10, 3, 4, 0.5, x, y);
                const double wy = y + 0.05 * fbm(seed + 15, 3, 4, 0.5, x, y);
                const double ux = wx - std::floor(wx), uy = wy - std::floor(wy);
                const double ridged = fbm(seed + 11, 4, 7, 0.55, ux, uy, true);
                const double fine = fbm(seed + 12, 8, 6, 0.6, x, y);
                double ph = 5.0 * ux + 2.0 * uy + 0.35 * fbm(seed + 16, 4, 3, 0.5, x, y);
                ph -= std::floor(ph);
                const double strata = 0.08 * std::sin(TAU * ph);
                h.at(i, j) = 0.60 * ridged + 0.32 * fine + strata;
            }
        Field low = blur(h, 4);
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++) {
                double x, y;
                xy(i, j, x, y);
                const double cavity = std::clamp((h.at(i, j) - low.at(i, j)) * 7.0, -0.6, 0.6);
                const double tone = 1.0 + 0.38 * fbm(seed + 13, 6, 6, 0.62, x, y) + 0.65 * cavity;
                const double warm = 0.08 * fbm(seed + 14, 3, 4, 0.5, x, y);
                const std::size_t k = (std::size_t(j) * std::size_t(n) + std::size_t(i)) * 4;
                m[k] = std::max(tone * (1 + warm), 0.05), m[k + 1] = std::max(tone, 0.05), m[k + 2] = std::max(tone * (1 - warm), 0.05);
                m[k + 3] = 1.0 - 0.3 * cavity;
            }
        finish(h, 0.90, t.normal[0]);
        finish_albedo(m, n, t.albedo[0]);
    }

    // Strata (7): flat-lying beds the weather has cut down through. A bed shows
    // where the worn surface passes its height, so its outcrop follows the
    // contours; hard beds stand as steps, soft ones slope back, and gullies cross them.
    {
        constexpr int BEDS = 16;   // across the tile's relief
        struct Bed {
            double hard, tone, warm;
        };
        Rng rng(seed + 81);
        std::array<Bed, 64> beds;
        for (Bed &b : beds)
            b = {rng.uniform(), rng.uniform(-1, 1), rng.uniform(-1, 1)};
        Field h(n);
        std::vector<double> m(px * 4);
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++) {
                double x, y;
                xy(i, j, x, y);
                const double wx = x + 0.04 * fbm(seed + 82, 3, 4, 0.5, x, y), wy = y + 0.04 * fbm(seed + 83, 3, 4, 0.5, x, y);
                const double ux = wx - std::floor(wx), uy = wy - std::floor(wy);
                const double gully = std::exp(-std::pow(fbm(seed + 84, 6, 5, 0.55, ux, uy) / 0.10, 2));
                const double ground = 0.5 + 0.45 * fbm(seed + 85, 3, 6, 0.47, ux, uy) - 0.05 * gully;
                const double at = std::clamp(ground, 0.0, 1.0) * BEDS + 8, k = std::floor(at), up = at - k;
                const Bed &b = beds[std::size_t(k)], &over = beds[std::size_t(k) + 1];
                // A hard bed: a flat bench, then a cliff at its top; a soft one nearly an even slope.
                const double cliff = smooth01((up - 0.65) / 0.35);
                h.at(i, j) = (k + up * (1 - 0.8 * b.hard) + 0.8 * b.hard * cliff) / BEDS + 0.006 * fbm(seed + 86, 16, 5, 0.6, x, y);
                const double edge = smooth01((up - 0.90) / 0.10);   // over into the next bed within a texel or two
                const double shade = b.tone + edge * (over.tone - b.tone), warm = b.warm + edge * (over.warm - b.warm);
                const double tone = std::max(1.0 + 0.30 * shade - 0.20 * b.hard * cliff * (1 - edge) + 0.16 * fbm(seed + 87, 8, 6, 0.6, x, y) - 0.12 * gully, 0.1);
                const std::size_t q = (std::size_t(j) * std::size_t(n) + std::size_t(i)) * 4;
                m[q] = tone * (1 + 0.07 * warm), m[q + 1] = tone, m[q + 2] = tone * (1 - 0.07 * warm);
                m[q + 3] = 1.0 + 0.06 * shade;
            }
        finish(h, 0.45, t.normal[7]);
        finish_albedo(m, n, t.albedo[7]);
    }

    // Soil / desert / regolith (1).
    {
        Field h(n);
        std::vector<double> m(px * 4, 1.0);
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++) {
                double x, y;
                xy(i, j, x, y);
                h.at(i, j) = 0.025 * fbm(seed + 21, 6, 7, 0.55, x, y);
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
        std::vector<double> dune_crest(px, 0.0);
        if (wind > 0) {
            // Strongly domain-warped desert dune ergs mixed with stony/alluvial flats
            // and shallow wadi channels (integer wave vectors keep the tile periodic).
            for (int j = 0; j < n; j++)
                for (int i = 0; i < n; i++) {
                    double x, y;
                    xy(i, j, x, y);
                    const double w1 = fbm(seed + 23, 2, 4, 0.55, x, y);
                    const double w2 = fbm(seed + 27, 3, 4, 0.55, x, y);
                    double s = 0, crest = 0;
                    const int kx[3] = {5, 13, 31}, ky[3] = {2, -7, 13};
                    const double amp[3] = {1.0, 0.45, 0.16};
                    const double wmul[3] = {0.55, 0.9, 1.3};
                    for (int q = 0; q < 3; q++) {
                        double ph = kx[q] * x + ky[q] * y + wmul[q] * (q == 1 ? w2 : w1);
                        ph -= std::floor(ph);
                        const double saw = ph < 0.72 ? ph / 0.72 : (1 - ph) / 0.28;   // gentle stoss, steep lee
                        const double prof = saw * saw * (3 - 2 * saw);
                        s += amp[q] * prof / std::hypot(double(kx[q]), double(ky[q]));
                        crest += amp[q] * (prof - 0.5);
                    }
                    const double erg = smooth01(0.45 + 1.1 * fbm(seed + 24, 2, 4, 0.55, x, y));   // dune seas vs deflation flats
                    const double wx = x + 0.06 * w1, wy = y + 0.06 * w2;
                    const double wadi = std::max(0.0, 0.28 - std::abs(fbm(seed + 28, 4, 5, 0.55, wx - std::floor(wx), wy - std::floor(wy))));
                    const double playa = smooth01(1.8 * fbm(seed + 29, 3, 3, 0.5, x, y) - 0.55) * (1 - erg);
                    h.at(i, j) += wind * arid * (0.22 * s * (0.12 + 0.88 * erg) * (1 - 0.85 * playa) - 0.05 * wadi * (1 - 0.7 * erg));
                    dune_crest[std::size_t(j) * std::size_t(n) + std::size_t(i)] =
                        wind * arid * (0.26 * crest * erg + 0.40 * playa - 0.55 * wadi * (1 - erg));
                }
        }
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++) {
                double x, y;
                xy(i, j, x, y);
                const std::size_t q = std::size_t(j) * std::size_t(n) + std::size_t(i), k = q * 4;
                const double grain = fbm(seed + 25, 4, 6, 0.62, x, y);
                const double hamada = fbm(seed + 30, 3, 4, 0.55, x, y);   // rocky gravel plains vs bright sand
                const double tone =
                    std::max(1.0 + 0.34 * grain + 0.24 * hamada + dune_crest[q] + std::min(bright[q], 0.35) * craters, 0.12);
                const double ox = 0.16 * fbm(seed + 26, 3, 5, 0.55, x, y) - 0.22 * dune_crest[q];
                m[k] = tone * (1 + ox), m[k + 1] = tone, m[k + 2] = tone * (1 - ox);
                m[k + 3] = 1.0 - 0.20 * dune_crest[q] + 0.12 * hamada;
            }
        finish(h, 0.045 + 0.20 * craters, t.normal[1]);
        finish_albedo(m, n, t.albedo[1]);
    }

    // Ice and snow (2): airless cryo-shells keep warped tectonic fractures;
    // worlds with atmosphere get wind-scoured sastrugi, snowdrifts and subtle
    // warped crevasse bands (no stained-glass Voronoi polygons).
    {
        Field h(n);
        std::vector<double> m(px * 4);
        const double snowy = smooth01((std::log10(std::max(bar, 1e-9)) + 2.5) / 1.0);   // 0 airless, 1 from ~30 mbar
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++) {
                double x, y;
                xy(i, j, x, y);
                const double wx = x + 0.05 * fbm(seed + 35, 3, 4, 0.55, x, y);
                const double wy = y + 0.05 * fbm(seed + 36, 3, 4, 0.55, x, y);
                const double ux = wx - std::floor(wx), uy = wy - std::floor(wy);
                double f1, f2, g1, g2;
                worley(seed + 31, 6, ux, uy, f1, f2);
                worley(seed + 32, 24, ux, uy, g1, g2);
                const double crack = std::exp(-std::pow((f2 - f1) / 0.05, 2)), fine = std::exp(-std::pow((g2 - g1) / 0.08, 2));
                const double c_shell = std::max(crack, 0.5 * fine);
                // Sastrugi and drifts for snowy worlds: warped wind ripples + gentle swells.
                const double sw = fbm(seed + 37, 3, 4, 0.55, x, y);
                double sp1 = 6.0 * x + 2.0 * y + 0.65 * sw;
                sp1 -= std::floor(sp1);
                double sp2 = 17.0 * x + 7.0 * y + 1.1 * sw;
                sp2 -= std::floor(sp2);
                const double sastrugi = 0.5 * std::sin(TAU * sp1) + 0.25 * std::sin(TAU * sp2);
                const double drift = fbm(seed + 33, 3, 6, 0.55, ux, uy);
                const double crevasse = std::exp(-std::pow(fbm(seed + 38, 4, 4, 0.5, ux, uy) / 0.09, 2)) *
                                        smooth01(0.4 + fbm(seed + 39, 2, 3, 0.5, x, y));
                const double h_shell = 0.03 * drift - 0.012 * crack - 0.003 * fine;
                const double h_snow = 0.025 * drift + 0.006 * sastrugi - 0.005 * crevasse;
                h.at(i, j) = (1 - snowy) * h_shell + snowy * h_snow;
                const double c = (1 - snowy) * c_shell + snowy * (0.14 * crevasse);
                const double blue = (1 - snowy) * c_shell;   // snow from space is matte white; only bare cryo-cracks tint blue
                const std::size_t k = (std::size_t(j) * std::size_t(n) + std::size_t(i)) * 4;
                const double tone = 1.0 + 0.04 * fbm(seed + 34, 5, 5, 0.55, x, y) + snowy * 0.03 * sastrugi - 0.18 * c;
                m[k] = tone * (1 - 0.12 * blue), m[k + 1] = tone * (1 - 0.04 * blue), m[k + 2] = tone * (1 + 0.06 * blue);
                m[k + 3] = 1.0 + 0.40 * blue + snowy * 0.05 * (1 - sastrugi);
            }
        finish(h, 0.14 - 0.04 * snowy, t.normal[2]);
        finish_albedo(m, n, t.albedo[2]);
    }

    // Grassland, steppe, savanna, tundra (3): low-relief rolling plains,
    // dendritic moisture swales and subtle ecological patchiness (no tree crowns).
    {
        Field h(n);
        std::vector<double> m(px * 4);
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++) {
                double x, y;
                xy(i, j, x, y);
                const double wx = x + 0.05 * fbm(seed + 61, 3, 4, 0.55, x, y);
                const double wy = y + 0.05 * fbm(seed + 62, 3, 4, 0.55, x, y);
                const double ux = wx - std::floor(wx), uy = wy - std::floor(wy);
                const double roll = fbm(seed + 63, 4, 6, 0.55, ux, uy);
                // Dendritic drainage/moisture swales: low valleys greener and slightly smoother.
                const double swale = std::exp(-std::pow(fbm(seed + 64, 5, 5, 0.55, ux, uy) / 0.18, 2));
                const double fine = fbm(seed + 65, 16, 5, 0.6, x, y);
                h.at(i, j) = 0.025 * roll - 0.012 * swale + 0.008 * fine;
                const double patch = fbm(seed + 66, 6, 6, 0.60, ux, uy);
                const double tone = std::max(1.0 + 0.26 * patch - 0.22 * swale + 0.14 * fine, 0.15);
                const double dry = 0.11 * patch - 0.09 * swale;
                const std::size_t k = (std::size_t(j) * std::size_t(n) + std::size_t(i)) * 4;
                m[k] = tone * (1 + dry), m[k + 1] = tone * (1 + 0.03 * swale), m[k + 2] = tone * (1 - 0.8 * dry);
                m[k + 3] = 1.0 + 0.12 * patch - 0.10 * swale;
            }
        finish(h, 0.12, t.normal[3]);
        finish_albedo(m, n, t.albedo[3]);
    }

    // Forest (4): scale-invariant fractal canopy stands, wooded ridges,
    // riverine valleys and clearings (multi-octave billowed/ridged fBm, no
    // fixed-size Worley circles that read as bubbles from orbit).
    {
        Field h(n);
        std::vector<double> m(px * 4), cleared(px);   // the clearings, as the canopy's height has them
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++) {
                double x, y;
                xy(i, j, x, y);
                const double wx = x + 0.04 * fbm(seed + 41, 3, 4, 0.55, x, y);
                const double wy = y + 0.04 * fbm(seed + 42, 3, 4, 0.55, x, y);
                const double ux = wx - std::floor(wx), uy = wy - std::floor(wy);
                const double stands = fbm(seed + 43, 4, 7, 0.58, ux, uy, true);
                const double canopy = fbm(seed + 44, 12, 6, 0.62, x, y);
                const double clearing = smooth01(0.25 + 1.1 * fbm(seed + 45, 3, 4, 0.55, ux, uy));   // 1 wooded, 0 clearing
                cleared[std::size_t(j) * std::size_t(n) + std::size_t(i)] = clearing;
                h.at(i, j) = 0.035 * stands * (0.4 + 0.6 * clearing) + 0.018 * canopy;
            }
        Field low = blur(h, 5);
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++) {
                double x, y;
                xy(i, j, x, y);
                const double cavity = std::clamp((h.at(i, j) - low.at(i, j)) * 22.0, -0.6, 0.6);
                const double clearing = cleared[std::size_t(j) * std::size_t(n) + std::size_t(i)];
                const double vary = fbm(seed + 46, 8, 6, 0.62, x, y);
                const double tone = std::max(1.0 + 0.45 * cavity + 0.28 * vary + 0.30 * (1 - clearing), 0.12);
                const double warm = 0.11 * (1 - clearing) + 0.08 * vary;
                const std::size_t k = (std::size_t(j) * std::size_t(n) + std::size_t(i)) * 4;
                m[k] = tone * (1 + warm), m[k + 1] = tone, m[k + 2] = tone * (1 - warm);
                m[k + 3] = 1.0 - 0.18 * cavity;
            }
        finish(h, 0.38, t.normal[4]);
        finish_albedo(m, n, t.albedo[4]);
    }

    // Water (5): multi-scale directional ocean swell and capillary chop,
    // modulated by broad wind-gust / calm-slick patches. Neutral albedo RGB;
    // roughness and gentle normal breakup give orbital oceans realistic glint.
    {
        Field h(n);
        std::vector<double> m(px * 4, 1.0);
        const int kx[5] = {5, -9, 14, -23, 37}, ky[5] = {3, 6, -11, -15, 29};
        const double amp[5] = {1.0, 0.65, 0.42, 0.26, 0.15};
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++) {
                double x, y;
                xy(i, j, x, y);
                const double gust = smooth01(0.5 + 1.1 * fbm(seed + 71, 2, 4, 0.55, x, y));   // calm slicks vs windy sea
                const double warp = 0.25 * fbm(seed + 72, 3, 3, 0.5, x, y);
                double s = 0;
                for (int q = 0; q < 5; q++) {
                    const double ph = TAU * (kx[q] * x + ky[q] * y) + warp * (q + 1);
                    // Slightly sharpened wave crests.
                    const double w = std::sin(ph);
                    s += amp[q] * (w + 0.2 * w * w) / std::hypot(double(kx[q]), double(ky[q]));
                }
                const double chop = 0.025 * fbm(seed + 73, 16, 5, 0.6, x, y);
                h.at(i, j) = (0.35 + 0.65 * gust) * (s + chop);
                const std::size_t k = (std::size_t(j) * std::size_t(n) + std::size_t(i)) * 4;
                m[k] = m[k + 1] = m[k + 2] = 1.0;
                m[k + 3] = 0.65 + 0.70 * gust;   // calm slicks sharp glint, windy patches broader
            }
        finish(h, 0.05, t.normal[5]);
        finish_albedo(m, n, t.albedo[5]);
    }

    // Cloud (6): cumulus cells in rows and clumps, billowing (Worley cells at two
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
        finish(h, 0.30, t.normal[6]);
        finish_albedo(m, n, t.albedo[6]);
    }
    return t;
}

void write_detail_tiles(const DetailTiles &tiles, const std::string &prefix, const std::string &sep,
                        std::vector<std::string> &files, int count)
{
    const std::size_t px = std::size_t(tiles.size) * std::size_t(tiles.size);
    auto byte = [](double v) { return uint8_t(std::lround(std::clamp(v, 0.0, 1.0) * 255.0)); };
    for (int m = 0; m < count; m++) {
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
