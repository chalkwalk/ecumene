#include "core/sweep.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "core/cube.hpp"
#include "core/outputs.hpp"
#include "core/params.hpp"
#include "core/png.hpp"

namespace ecumene {

namespace {

double srgb(double v)
{
    v = std::clamp(v, 0.0, 1.0);
    return v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1.0 / 2.4) - 0.055;
}

// The albedo as an equirectangular image, w x w/2, sRGB in [0, 255].
std::vector<float> equirect(const BakedWorld &b, int w)
{
    const int h = w / 2;
    const double pi = 3.14159265358979323846;
    std::vector<float> out(std::size_t(w) * std::size_t(h) * 3);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            Vec3 d = direction_from_lat_lon(pi / 2 - pi * (y + 0.5) / h, -pi + 2 * pi * (x + 0.5) / w);
            float t[4];
            sample_map(b.albedo, b.size, d.x, d.y, d.z, t);
            for (int c = 0; c < 3; c++)
                out[(std::size_t(y) * std::size_t(w) + std::size_t(x)) * 3 + std::size_t(c)] = float(255 * srgb(t[c]));
        }
    return out;
}

// A box blur of radius r, twice, wrapping in x and clamping in y.
std::vector<float> blur(const std::vector<float> &img, int w, int h, int r)
{
    std::vector<float> a = img, t(img.size());
    for (int pass = 0; pass < 2; pass++) {
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
                for (int c = 0; c < 3; c++) {
                    double s = 0;
                    for (int k = -r; k <= r; k++)
                        s += a[(std::size_t(y) * std::size_t(w) + std::size_t((x + k + w) % w)) * 3 + std::size_t(c)];
                    t[(std::size_t(y) * std::size_t(w) + std::size_t(x)) * 3 + std::size_t(c)] = float(s / (2 * r + 1));
                }
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
                for (int c = 0; c < 3; c++) {
                    double s = 0;
                    for (int k = -r; k <= r; k++)
                        s += t[(std::size_t(std::clamp(y + k, 0, h - 1)) * std::size_t(w) + std::size_t(x)) * 3 + std::size_t(c)];
                    a[(std::size_t(y) * std::size_t(w) + std::size_t(x)) * 3 + std::size_t(c)] = float(s / (2 * r + 1));
                }
    }
    return a;
}

}   // namespace

std::vector<double> sweep_values(const SweepOptions &o)
{
    if (o.steps < 2)
        throw std::invalid_argument("a sweep needs at least 2 steps");
    if (o.log && (o.from <= 0 || o.to <= 0))
        throw std::invalid_argument("a geometric sweep needs positive ends");
    std::vector<double> v;
    for (int i = 0; i < o.steps; i++) {
        double t = double(i) / (o.steps - 1);
        v.push_back(o.log ? o.from * std::pow(o.to / o.from, t) : o.from + (o.to - o.from) * t);
    }
    return v;
}

std::vector<SweepStep> sweep(Device &device, const World &world, const SweepOptions &o,
                             void (*progress)(const SweepStep &, int, int))
{
    const Param *p = find_param(o.key);
    if (!p || (p->kind != ParamKind::Number && p->kind != ParamKind::Integer))
        throw std::invalid_argument("`" + o.key + "` is not a numeric world key");
    const std::vector<double> values = sweep_values(o);
    const int w = 4 * o.size, h = w / 2, gap = 4;
    std::vector<uint8_t> strip;
    if (!o.strip.empty())
        strip.assign(std::size_t(w) * std::size_t(o.steps * (h + gap) - gap) * 3, 0);
    std::vector<SweepStep> out;
    std::vector<float> prev;
    for (int i = 0; i < o.steps; i++) {
        World wd = world;
        wd.numbers[o.key] = p->kind == ParamKind::Integer ? std::round(values[std::size_t(i)]) : values[std::size_t(i)];
        BakedWorld b = bake_world(device, wd, o.size, o.bake);
        SweepStep s;
        s.value = wd.numbers[o.key];
        s.note = b.note;
        std::vector<float> img = equirect(b, w);
        std::vector<float> smooth = blur(img, w, h, std::max(1, w / 128));
        if (!prev.empty()) {
            double sum = 0;
            for (std::size_t k = 0; k < smooth.size(); k++)
                sum += std::abs(smooth[k] - prev[k]);
            s.change = sum / double(smooth.size());
        }
        prev = smooth;
        if (!strip.empty())
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w * 3; x++)
                    strip[(std::size_t(i * (h + gap) + y) * std::size_t(w)) * 3 + std::size_t(x)] =
                        uint8_t(std::lround(img[std::size_t(y) * std::size_t(w) * 3 + std::size_t(x)]));
        out.push_back(s);
        if (progress)
            progress(s, i, o.steps);
    }
    if (!strip.empty())
        write_png8(o.strip, w, o.steps * (h + gap) - gap, 3, strip);
    return out;
}

std::vector<int> sweep_seams(const std::vector<SweepStep> &steps, double factor, double floor)
{
    std::vector<double> c;
    for (std::size_t i = 1; i < steps.size(); i++)
        c.push_back(steps[i].change);
    if (c.empty())
        return {};
    std::vector<double> sorted = c;
    std::sort(sorted.begin(), sorted.end());
    double median = sorted[sorted.size() / 2];
    std::vector<int> seams;
    for (std::size_t i = 0; i < c.size(); i++)
        if (c[i] > factor * median && c[i] > floor)
            seams.push_back(int(i + 1));
    return seams;
}

}   // namespace ecumene
