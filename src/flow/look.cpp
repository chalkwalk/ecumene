#include "flow/look.hpp"

#include <algorithm>
#include <cmath>

#include "core/cube.hpp"

namespace ecumene::flow {

namespace {

constexpr double LUMA[3] = {0.2126, 0.7152, 0.0722};
constexpr double PI = 3.14159265358979323846;
// pbr_maps.py's settings as lab_review.py ran it: normals at twice true slope,
// a quarter of the cavity term as occlusion; veiled worlds' normals at a
// tenth of that and no occlusion. Ecumene's normals are true scale, so the
// strengths are relative to that.
constexpr double NORMAL_STRENGTH = 1.0, VEILED_NORMAL_STRENGTH = 0.05;
constexpr double MAX_ALBEDO = 0.95;

double hash01(uint32_t x, uint32_t y, uint32_t z)
{
    uint32_t h = x * 0x8da6b343U ^ y * 0xd8163841U ^ z * 0xcb1ab31fU ^ 0x9e3779b9U;
    h ^= h >> 16;
    h *= 0x7feb352dU;
    h ^= h >> 15;
    h *= 0x846ca68bU;
    h ^= h >> 16;
    return double(h) / 4294967296.0;
}

// Trilinear value noise on a 32-cell grid that wraps, as pbr_maps.py's.
double grid_noise(double x, double y, double z)
{
    double fx = std::floor(x), fy = std::floor(y), fz = std::floor(z);
    double ax = x - fx, ay = y - fy, az = z - fz;
    auto w = [](double v, int o) { return uint32_t(((long(v) + o) % 32 + 32) % 32); };
    double r = 0;
    for (int k = 0; k < 2; k++)
        for (int j = 0; j < 2; j++)
            for (int i = 0; i < 2; i++)
                r += (i ? ax : 1 - ax) * (j ? ay : 1 - ay) * (k ? az : 1 - az) *
                     hash01(w(fx, i), w(fy, j), w(fz, k));
    return r;
}

// Streaks along the latitude circles, 0 to 1 (pbr_maps.py's wisps()).
double wisps(const Vec3 &d)
{
    double out = 0;
    const double scales[3][2] = {{2.0, 0.5}, {4.5, 0.3}, {10.0, 0.2}};
    for (const auto &s : scales)
        out += s[1] * grid_noise(d.x * s[0] + 16, d.y * s[0] * 5 + 16, d.z * s[0] + 16);
    return std::clamp((out - 0.42) / 0.2, 0.0, 1.0);
}

// Value noise that never repeats, 0 to 1.
double open_noise(double x, double y, double z, uint32_t seed)
{
    const double fx = std::floor(x), fy = std::floor(y), fz = std::floor(z);
    auto ease = [](double t) { return t * t * (3 - 2 * t); };
    const double ax = ease(x - fx), ay = ease(y - fy), az = ease(z - fz);
    double r = 0;
    for (int k = 0; k < 2; k++)
        for (int j = 0; j < 2; j++)
            for (int i = 0; i < 2; i++)
                r += (i ? ax : 1 - ax) * (j ? ay : 1 - ay) * (k ? az : 1 - az) *
                     hash01(uint32_t(int(fx) + i) + seed * 2654435761U, uint32_t(int(fy) + j), uint32_t(int(fz) + k));
    return r;
}

// Neptune's white clouds: methane ice in threads 50 to 200 km wide and thousands
// long, drawn out along the latitudes some 50 km over the deck (Voyager 2: Smith et
// al. 1989). They gather in a few belts a side, where the air rises; which, the seed
// says. `streaks` of 1 covers 5.5 % of the world, thin edges and all (ours). `lift`: how much brighter the
// deck stands here than its latitude: they form over what rises.
constexpr double STREAK_SHARE = 0.055;
std::vector<float> methane_streaks(const std::vector<Vec3> &dir, const std::vector<double> &area, const std::vector<float> &lift,
                                   double streaks, uint32_t seed, int size)
{
    const double finest = size / (PI / 2);   // texels to a radian
    struct Belt { double lat, width, strength; };
    std::vector<Belt> belts;
    for (uint32_t k = 0; k < 6; k++)   // three a side, 20 to 70 degrees
        belts.push_back({(k % 2 ? 1 : -1) * (0.35 + 0.87 * (double(k / 2) + hash01(k, 1, seed)) / 3), 0.035 + 0.06 * hash01(k, 2, seed),
                         0.6 + 0.4 * hash01(k, 3, seed)});
    std::vector<float> x(dir.size());
    for (std::size_t t = 0; t < dir.size(); t++) {
        const Vec3 &d = dir[t];
        const double bend = 0.05 * (open_noise(d.x * 2.2 + 9, d.y * 2.2, d.z * 2.2, seed + 5) - 0.5), y = d.y + bend;   // the jets meander
        const double lat = std::asin(std::clamp(y, -1.0, 1.0));
        double belt = 0, threads = 0, amp = 0.8, f = 3;
        for (const Belt &b : belts)
            belt = std::max(belt, b.strength * std::exp(-std::pow((lat - b.lat) / b.width, 2)));
        for (uint32_t o = 0; o < 6; o++, amp *= 0.92, f *= 2.03)
            threads += amp * std::clamp(2 - 2 * f * 13 / finest, 0.0, 1.0) * (open_noise(d.x * f, y * f * 13, d.z * f, seed + 11 + o) - 0.5);
        x[t] = float(threads + 0.75 * belt + 0.12 * std::clamp(double(lift[t]), -1.5, 2.5));
    }
    // The level only so much of the world stands above.
    std::vector<uint32_t> order(x.size());
    for (std::size_t t = 0; t < x.size(); t++)
        order[t] = uint32_t(t);
    std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) { return x[a] > x[b]; });
    double sphere = 0, above = 0;
    for (double a : area)
        sphere += a;
    std::size_t at = 0;
    while (at + 1 < order.size() && above < STREAK_SHARE * streaks * sphere)
        above += area[order[at++]];
    const double level = x[order[at]];
    for (float &v : x) {
        const double u = std::clamp((v - level) / 0.5 + 0.12, 0.0, 1.0);   // thin at the edges, white in the middle
        v = float(0.95 * u * u * (3 - 2 * u));
    }
    return x;
}

// The Y wave's multiplier on each channel (pbr_maps.py's y_wave()).
void y_wave(const Vec3 &d, double strength, double m[3])
{
    double lat = std::asin(std::clamp(d.y, -1.0, 1.0)), lon = std::atan2(d.x, d.z);
    double phase = std::fmod(lon + 1.1 * std::abs(lat) + 0.25 * std::sin(5 * lat + lon) + PI, 2 * PI);
    if (phase < 0)
        phase += 2 * PI;
    phase -= PI;
    double band = std::exp(-std::pow(phase / 0.55, 2)) * std::exp(-std::pow(lat / 1.05, 4));
    band = band * (0.55 + 0.45 * wisps(d)) + 0.25 * std::exp(-std::pow((std::abs(lat) - 1.1) / 0.14, 2));
    const double tint[3] = {0.65, 0.85, 1.15};
    for (int c = 0; c < 3; c++)
        m[c] = 1 - strength * band * tint[c];
}

}   // namespace

void apply_look(BakedWorld &b, const GiantLook &look)
{
    const int n = b.size;
    const std::size_t texels = std::size_t(6) * std::size_t(n) * std::size_t(n);
    std::vector<Vec3> dir(texels);
    std::vector<double> area(texels), lum(texels);
    for (int f = 0, t = 0; f < 6; f++)
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++, t++) {
                dir[std::size_t(t)] = cube_texel_direction(f, i, j, n);
                area[std::size_t(t)] = cube_texel_solid_angle(i, j, n);
            }
    for (std::size_t t = 0; t < texels; t++)
        lum[t] = LUMA[0] * b.albedo[t * 4] + LUMA[1] * b.albedo[t * 4 + 1] + LUMA[2] * b.albedo[t * 4 + 2];

    // Cirrus, from the deck as baked: where it stands `cirrus` mean deviations
    // brighter than its latitude, hollowed out where solid over a wide area.
    if (look.cirrus > 0 || look.streaks > 0) {
        const int bins = 720;
        std::vector<int> band(texels);
        std::vector<double> count(bins), mean(bins), spread(bins);
        for (std::size_t t = 0; t < texels; t++) {
            double lat = std::asin(std::clamp(dir[t].y, -1.0, 1.0));
            band[t] = std::clamp(int((lat / PI + 0.5) * bins), 0, bins - 1);
            count[std::size_t(band[t])] += 1;
            mean[std::size_t(band[t])] += lum[t];
        }
        for (int k = 0; k < bins; k++)
            mean[std::size_t(k)] /= std::max(count[std::size_t(k)], 1.0);
        for (std::size_t t = 0; t < texels; t++)
            spread[std::size_t(band[t])] += std::abs(lum[t] - mean[std::size_t(band[t])]);
        for (int k = 0; k < bins; k++)
            spread[std::size_t(k)] /= std::max(count[std::size_t(k)], 1.0);
        std::vector<float> cover(texels), lift(texels);
        for (std::size_t t = 0; t < texels; t++) {
            std::size_t k = std::size_t(band[t]);
            double z = (lum[t] - mean[k]) / std::max(spread[k], 1e-6);
            lift[t] = float(z);
            cover[t] = look.cirrus <= 0 ? 0.0f : float(std::pow(std::clamp((z - look.cirrus) / 4, 0.0, 1.0), 1.5));
        }
        std::vector<float> around = box_faces(cover, n, std::max(3, n / 24) | 1);
        b.clouds.assign(texels * 4, 1.0f);
        for (std::size_t t = 0; t < texels; t++)
            b.clouds[t * 4 + 3] = float(cover[t] * 0.8 * wisps(dir[t]) * (1 - std::clamp(around[t] / 0.3, 0.0, 1.0)));
        if (look.streaks > 0) {
            const std::vector<float> white = methane_streaks(dir, area, lift, look.streaks, look.seed, n);
            for (std::size_t t = 0; t < texels; t++)
                b.clouds[t * 4 + 3] = 1 - (1 - b.clouds[t * 4 + 3]) * (1 - white[t]);
        }
    }

    // Albedo: the mean by solid angle scaled to the Bond albedo, a blank
    // planet's contrast raised to the floor, the Y wave.
    double total = 0, mean = 0;
    for (std::size_t t = 0; t < texels; t++)
        mean += lum[t] * area[t], total += area[t];
    mean /= total;
    double var = 0;
    for (std::size_t t = 0; t < texels; t++)
        var += (lum[t] - mean) * (lum[t] - mean) * area[t];
    double rms = std::sqrt(var / total) / mean;
    double scale = look.bond / mean, stretch = std::max(1.0, look.contrast_floor / std::max(rms, 1e-6));
    for (std::size_t t = 0; t < texels; t++) {
        double c[3];
        for (int k = 0; k < 3; k++)
            c[k] = b.albedo[t * 4 + std::size_t(k)] * scale;
        if (look.y_wave > 0) {
            double m[3];
            y_wave(dir[t], look.y_wave, m);
            for (int k = 0; k < 3; k++)
                c[k] *= m[k];
        }
        if (stretch > 1) {
            double l = LUMA[0] * c[0] + LUMA[1] * c[1] + LUMA[2] * c[2];
            double g = std::max(0.0, (look.bond + (l - look.bond) * stretch) / std::max(l, 1e-6));
            for (double &x : c)
                x *= g;
        }
        for (int k = 0; k < 3; k++)
            b.albedo[t * 4 + std::size_t(k)] = float(std::clamp(c[k], 0.0, MAX_ALBEDO));
    }

    // Normals and occlusion.
    double ns = look.veiled ? VEILED_NORMAL_STRENGTH : NORMAL_STRENGTH;
    double ao = look.veiled ? 0.0 : look.occlusion;
    for (std::size_t t = 0; t < texels; t++) {
        float *v = &b.normal[t * 4];
        double x = v[0] * ns, y = v[1] * ns, z = std::max(double(v[2]), 0.05);
        double len = std::sqrt(x * x + y * y + z * z);
        v[0] = float(x / len), v[1] = float(y / len), v[2] = float(z / len);
        b.orm[t * 4] = float(1 - ao * (1 - std::clamp(double(b.orm[t * 4]), 0.0, 1.0)));
    }
}

}   // namespace ecumene::flow
