#include "core/sweep.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <stdexcept>

#include "core/cube.hpp"
#include "core/outputs.hpp"
#include "core/params.hpp"
#include "core/png.hpp"
#include "rock/history.hpp"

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
    std::vector<std::vector<float>> smoothed;
    auto value_of = [&](double v) { return p->kind == ParamKind::Integer ? std::round(v) : v; };
    BakeOptions base = o.bake;
    if (o.hold_history) {
        base.held_history = std::make_shared<rock::History>();
        if (is_rocky(world))
            bake_world(device, world, o.size, base);   // fills it, at the world file's own values
        if (base.held_history->height.empty()) {
            // The world file's own values make no history: nothing to hold,
            // so a step must not fill it at its own value.
            std::fprintf(stderr, "sweep: the world file's own values make no history; --hold-history ignored\n");
            base.held_history.reset();
        }
    }
    auto bake_at = [&](double v, std::string *note, std::vector<float> *img, int frame = -1) {
        World wd = world;
        wd.numbers[o.key] = v;
        BakeOptions one = base;
        // The look as seen: the air composed over the surface; a frame keeps
        // its layers apart, for a renderer to light.
        one.bake_down = o.frames.empty();
        BakedWorld b = bake_world(device, wd, o.size, one);
        if (frame >= 0) {
            char leaf[16];
            std::snprintf(leaf, sizeof leaf, "%03d", frame);
            OutputOptions files;
            files.dir = o.frames + "/" + leaf;
            files.exr = false;
            files.faces = false;
            write_world(wd, b, files);
        }
        if (note)
            *note = b.note;
        std::vector<float> im = equirect(b, w);
        std::vector<float> sm = blur(im, w, h, std::max(1, w / 128));
        if (img)
            *img = std::move(im);
        return sm;
    };
    auto difference = [](const std::vector<float> &a, const std::vector<float> &b) {
        double sum = 0;
        for (std::size_t k = 0; k < a.size(); k++)
            sum += std::abs(a[k] - b[k]);
        return sum / double(a.size());
    };
    for (int i = 0; i < o.steps; i++) {
        SweepStep s;
        s.value = value_of(values[std::size_t(i)]);
        std::vector<float> img;
        smoothed.push_back(bake_at(s.value, &s.note, &img, o.frames.empty() ? -1 : i));
        if (i > 0)
            s.change = difference(smoothed[std::size_t(i)], smoothed[std::size_t(i - 1)]);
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

    // Candidates, looked at closer.
    std::vector<double> c;
    for (std::size_t i = 1; i < out.size(); i++)
        c.push_back(out[i].change);
    std::sort(c.begin(), c.end());
    double median = c.empty() ? 0 : c[c.size() / 2];
    for (std::size_t i = 1; i < out.size() && o.frames.empty(); i++) {
        SweepStep &s = out[i];
        if (!(s.change > 3 * median && s.change > 1.0))
            continue;
        double a = out[i - 1].value, b = s.value;
        double mid = value_of(o.log ? std::sqrt(a * b) : (a + b) / 2);
        if (mid == a || mid == b) {   // a count: nothing between
            s.split = 1;
        } else {
            std::vector<float> m = bake_at(mid, nullptr, nullptr);
            double h1 = difference(m, smoothed[i - 1]), h2 = difference(smoothed[i], m);
            s.split = std::max(h1, h2) / std::max(h1 + h2, 1e-9);
        }
        s.seam = s.split > SEAM_SPLIT;
        if (progress)
            progress(s, -1, o.steps);
    }
    return out;
}

std::vector<int> sweep_seams(const std::vector<SweepStep> &steps)
{
    std::vector<int> seams;
    for (std::size_t i = 1; i < steps.size(); i++)
        if (steps[i].seam)
            seams.push_back(int(i));
    return seams;
}

}   // namespace ecumene
