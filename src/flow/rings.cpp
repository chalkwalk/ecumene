#include "flow/rings.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

#include "flow/pyrandom.hpp"

namespace ecumene::flow {

namespace {

using Row = std::vector<double>;

constexpr double G = 6.674e-11;
constexpr int TEXELS = 512;
constexpr double ICE_DENSITY = 900.0, ROCK_DENSITY = 2800.0;   // kg/m^3, of ring particles
constexpr double RESONANCE_WIDTH = 50.0;   // fitted to Mimas and the Cassini Division
constexpr double HILL_LANE = 8.0;          // half width, Hill radii: Pan and the Encke Gap

struct Values {
    const GiantDescription &d;
    double operator()(const char *key) const
    {
        auto it = d.values.find(key);
        if (it != d.values.end())
            return it->second;
        for (const GiantParam &p : giant_params())
            if (std::string(p.key) == key)
                return p.value;
        throw std::invalid_argument(std::string("no ring value ") + key);
    }
};

double planet_density(const Values &v)
{
    return 3 * v("gravity") / (4 * M_PI * G * v("radius_km") * 1000);
}

double ice_fraction(const Values &v, PyRandom &rng)
{
    if (v("ring_ice") >= 0)
        return v("ring_ice");
    const double t = v("temperature");
    const double share = std::min(1.0, std::max(0.0, (190 - t) / 50));
    return share * rng.uniform(0.85, 1);
}

double particle_density(double ice) { return 1 / (ice / ICE_DENSITY + (1 - ice) / ROCK_DENSITY); }

double roche(const Values &v, double ice)
{
    return 2.456 * std::pow(planet_density(v) / particle_density(ice), 1.0 / 3);
}

// Gaussian noise of unit spread, correlated over `scale` texels, by interpolated knots.
Row smooth_noise(PyRandom &rng, int n, double scale)
{
    const int knots = std::max(2, int(n / std::max(scale, 1.0)) + 2);
    Row k(static_cast<std::size_t>(knots));
    for (double &x : k)
        x = rng.gauss(0, 1);
    Row out(static_cast<std::size_t>(n));
    for (int i = 0; i < n; i++) {
        // np.interp(np.linspace(0, knots - 1, n), arange(knots), k)
        const double step = double(knots - 1) / double(n - 1);
        const double x = double(i) * step;
        int a = std::min(int(x), knots - 2);
        double f = x - a;
        out[std::size_t(i)] = i == n - 1 ? k.back() : k[std::size_t(a)] + f * (k[std::size_t(a) + 1] - k[std::size_t(a)]);
    }
    return out;
}

double smooth01(double x)
{
    x = std::clamp(x, 0.0, 1.0);
    return x * x * (3 - 2 * x);
}

// 0 below at, 1 above it.
double edge(double r, double at, double width)
{
    double x = std::clamp((r - at) / std::max(width, 1e-5) * 0.5 + 0.5, 0.0, 1.0);
    return x * x * (3 - 2 * x);
}

Row sheet(const Values &v, PyRandom &rng, const Row &r, double inner, double outer)
{
    const int n = int(v("ring_count"));
    std::vector<double> edges{inner};
    std::vector<double> cuts;
    for (int i = 0; i < std::max(0, n - 1); i++)
        cuts.push_back(inner + (outer - inner) * rng.random());
    std::sort(cuts.begin(), cuts.end());
    edges.insert(edges.end(), cuts.begin(), cuts.end());
    edges.push_back(outer);
    Row tau(r.size(), 0.0);
    double level = 0;
    for (std::size_t s = 0; s + 1 < edges.size(); s++) {
        level = 0.6 * level + rng.gauss(0, 0.9);   // neighbours are alike, not identical
        const double t = v("ring_tau") * std::exp(level);
        for (std::size_t i = 0; i < r.size(); i++)
            if (r[i] >= edges[s] && r[i] < edges[s + 1])
                tau[i] = t;
    }
    Row fine(r.size(), 0.0);
    for (int o = 0; o < 5; o++) {
        Row noise = smooth_noise(rng, int(r.size()), 48 / std::pow(2.0, o));
        const double w = std::pow(0.75, o);
        for (std::size_t i = 0; i < r.size(); i++)
            fine[i] += w * noise[i];
    }
    for (std::size_t i = 0; i < r.size(); i++)
        tau[i] *= std::exp(v("ring_texture") * 0.7 * fine[i]);
    return tau;
}

Row ringlets(const Values &v, PyRandom &rng, const Row &r, double inner, double outer,
             std::vector<std::pair<double, double>> &where)
{
    Row tau(r.size(), 0.0);
    for (int k = 0; k < int(v("ring_count")); k++) {
        const double at = rng.uniform(inner, outer);
        const double w = 0.004 * std::exp(rng.uniform(0, 2.2));
        const double t = v("ring_tau") * std::exp(rng.gauss(0.4, 0.7));
        for (std::size_t i = 0; i < r.size(); i++)
            tau[i] += t * edge(r[i], at - w, 0.004) * (1 - edge(r[i], at + w, 0.004));
        where.emplace_back(at, w);
    }
    return tau;
}

void moons(const Values &v, PyRandom &rng, double inner, double outer, std::vector<RingMoon> &out,
           std::vector<RingMoon> &lets)
{
    for (int k = 0; k < int(v("ring_moons")); k++) {
        const double mass = v("ring_moon_mass") * std::exp(-1.3 * k + rng.gauss(0, 0.5));
        if (k && rng.random() < 0.45)
            lets.push_back({rng.uniform(inner, outer), mass * 1e-3});
        else
            out.push_back({outer * rng.uniform(1.04, 1.7), mass});
    }
}

void sculpt(PyRandom &rng, const Row &r, Row &tau, const std::vector<RingMoon> &out,
            const std::vector<RingMoon> &lets)
{
    for (const RingMoon &m : out)
        for (int k = 2; k <= 4; k++) {
            const double at = m.radius * std::pow(double(k - 1) / k, 2.0 / 3);
            const double w = RESONANCE_WIDTH * m.radius * std::sqrt(m.mass) / k;
            if (w < 0.002)
                continue;
            const double floor = rng.uniform(0.03, 0.2);
            for (std::size_t i = 0; i < r.size(); i++)
                tau[i] = tau[i] * (1 - (1 - floor) * edge(r[i], at - w, 0.004) * (1 - edge(r[i], at + w, 0.004)));
            const double lam = 0.03 * rng.uniform(0.6, 1.4);
            const double amp = 0.5 * std::sqrt(std::min(1.0, w / 0.02));
            for (std::size_t i = 0; i < r.size(); i++) {
                const double x = std::max(r[i] - (at + w), 0.0);
                const double wave =
                    amp * std::exp(-x / (6 * lam)) * std::cos(2 * M_PI * x / (lam * (1 + 2 * x / (6 * lam))));
                tau[i] = tau[i] * (1 + wave * (r[i] > at + w ? 1.0 : 0.0));
            }
        }
    for (const RingMoon &m : lets) {
        const double w = std::max(HILL_LANE * m.radius * std::pow(m.mass / 3, 1.0 / 3), 0.003);
        for (std::size_t i = 0; i < r.size(); i++)
            tau[i] = tau[i] * (1 - 0.97 * edge(r[i], m.radius - w, 0.003) * (1 - edge(r[i], m.radius + w, 0.003)));
    }
}

// Faint narrow rings at the moons that feed them, ending at zero.
Row dust(const Values &v, PyRandom &rng, const Row &r, const std::vector<RingMoon> &out, double outer)
{
    Row tau(r.size());
    for (std::size_t i = 0; i < r.size(); i++) {
        const double x = (r[i] - outer) / 0.04;
        tau[i] = 0.03 * v("ring_dust") * std::exp(-(x * x)) * (r[i] > outer ? 1.0 : 0.0);
    }
    for (const RingMoon &m : out) {
        const double s = 0.03 * v("ring_dust") * rng.uniform(0.3, 1);
        for (std::size_t i = 0; i < r.size(); i++) {
            const double x = (r[i] - m.radius) / (0.012 * m.radius + 0.015);
            tau[i] = tau[i] + s * std::exp(-(x * x));
        }
    }
    for (double &t : tau)
        t = std::max(t - 0.003, 0.0);
    return tau;
}

// colorsys.hsv_to_rgb
void hsv_to_rgb(double h, double s, double v, double rgb[3])
{
    if (s == 0.0) {
        rgb[0] = rgb[1] = rgb[2] = v;
        return;
    }
    int i = int(h * 6.0);
    double f = h * 6.0 - i, p = v * (1.0 - s), q = v * (1.0 - s * f), t = v * (1.0 - s * (1.0 - f));
    i = i % 6;
    const double table[6][3] = {{v, t, p}, {q, v, p}, {p, v, t}, {p, q, v}, {t, p, v}, {v, p, q}};
    for (int k = 0; k < 3; k++)
        rgb[k] = table[i][k];
}

// Linear albedo per texel: the fresh material, darkened by age, most where thin.
std::vector<double> colours(const Values &v, PyRandom &rng, const Row &tau, double ice)
{
    const double fresh_ice[3] = {0.74, 0.71, 0.66};
    double tone[3];
    const double h = rng.uniform(0.0, 0.11), s = rng.uniform(0.1, 0.6);
    hsv_to_rgb(h, s, 1, tone);
    const double dark = rng.uniform(0.18, 0.36);
    const double t = (v("ring_stain") + 1) / 2;
    const double grey[3] = {0.05, 0.05, 0.055}, red[3] = {0.28, 0.12, 0.05};
    double fresh[3], stain[3];
    for (int k = 0; k < 3; k++) {
        fresh[k] = tone[k] * dark * (1 - ice) + fresh_ice[k] * ice;
        stain[k] = grey[k] * (1 - t) + red[k] * t;
    }
    std::vector<double> out(tau.size() * 3);
    for (std::size_t i = 0; i < tau.size(); i++) {
        const double dose = 1 - std::exp(-v("ring_age") / (0.35 + std::min(tau[i], 3.0)));
        for (int k = 0; k < 3; k++)
            out[i * 3 + std::size_t(k)] = fresh[k] * (1 - dose) + stain[k] * dose;
    }
    return out;
}

double synchronous(const Values &v)
{
    const double omega = 2 * M_PI / (v("rotation_h") * 3600);
    return std::pow(v("gravity") / (v("radius_km") * 1000 * std::pow(omega, 2)), 1.0 / 3);
}

double angle(double phi, double at)
{
    double x = std::fmod(phi - at + M_PI, 2 * M_PI);   // Python's % takes the divisor's sign
    if (x < 0)
        x += 2 * M_PI;
    return x - M_PI;
}

double srgb(double c)
{
    c = std::clamp(c, 0.0, 1.0);
    return c <= 0.0031308 ? c * 12.92 : 1.055 * std::pow(c, 1 / 2.4) - 0.055;
}

}   // namespace

Ring make_ring(const GiantDescription &desc)
{
    Ring ring;
    const Values v{desc};
    if (v("rings") < 1)
        return ring;
    PyRandom rng(uint64_t(desc.ring_seed.value_or(desc.seed)) * 7919 + 13);

    // ring(d, rng, tight=True)
    const double ice = ice_fraction(v, rng);
    const double limit = roche(v, ice);
    const double inner = std::min(v("ring_inner"), limit * 0.85);
    const double outer = inner + (limit - inner) * v("ring_width");
    std::vector<RingMoon> out, lets;
    moons(v, rng, inner, outer, out, lets);
    double reach = outer + 0.08;
    for (const RingMoon &m : out)
        if (m.radius < 3.9)
            reach = std::max(reach, m.radius + 0.08);
    const double w0 = std::max(1.0, inner - 0.02), w1 = std::min(3.995, reach);
    Row r(TEXELS);
    for (int i = 0; i < TEXELS; i++)   // np.linspace
        r[std::size_t(i)] = i == TEXELS - 1 ? w1 : double(i) * ((w1 - w0) / (TEXELS - 1)) + w0;
    std::vector<std::pair<double, double>> where;
    Row tau(TEXELS, 0.0);
    // Even rock sublimes: rings.py drops the ring above 1300 K; here it
    // fades out from 1200 to 1400 K (no seam), as rings.py outside that band.
    const double hot = v("temperature"), survives = v("ring_ice") < 0 ? 1 - smooth01((hot - 1200) / 200) : 1.0;
    if (survives > 0) {
        Row band(TEXELS);
        for (int i = 0; i < TEXELS; i++)
            band[std::size_t(i)] = edge(r[std::size_t(i)], inner, 0.01) * (1 - edge(r[std::size_t(i)], outer, 0.01));
        Row broad = sheet(v, rng, r, inner, outer);
        for (int i = 0; i < TEXELS; i++)
            broad[std::size_t(i)] *= band[std::size_t(i)];
        Row narrow = ringlets(v, rng, r, inner, outer, where);
        const double f = v("ring_fill");
        for (int i = 0; i < TEXELS; i++)
            tau[std::size_t(i)] = broad[std::size_t(i)] * f + narrow[std::size_t(i)] * band[std::size_t(i)] * (1 - f);
        sculpt(rng, r, tau, out, lets);
        Row faint = dust(v, rng, r, out, outer);
        for (int i = 0; i < TEXELS; i++)
            tau[std::size_t(i)] = tau[std::size_t(i)] + faint[std::size_t(i)];
        if (survives < 1)
            for (double &x : tau)
                x *= survives;
    }
    tau[0] = tau[1] = tau[TEXELS - 2] = tau[TEXELS - 1] = 0;   // the lab clamps
    const std::vector<double> albedo = colours(v, rng, tau, ice);

    // round_the_ring: arcs in some ringlets, spokes near synchronous orbit.
    Row phi(TEXELS);
    for (int j = 0; j < TEXELS; j++)
        phi[std::size_t(j)] = (j + 0.5) / TEXELS * 2 * M_PI - M_PI;
    std::vector<double> tau2(std::size_t(TEXELS) * TEXELS), albedo2(std::size_t(TEXELS) * TEXELS * 3);
    for (int j = 0; j < TEXELS; j++)
        for (int i = 0; i < TEXELS; i++) {
            const std::size_t t = std::size_t(j) * TEXELS + std::size_t(i);
            tau2[t] = tau[std::size_t(i)];
            for (int k = 0; k < 3; k++)
                albedo2[t * 3 + std::size_t(k)] = albedo[std::size_t(i) * 3 + std::size_t(k)];
        }
    const std::size_t arcs = std::min(std::size_t(std::max(0.0, v("ring_arcs"))), where.size());
    for (std::size_t pick : rng.sample(where.size(), arcs)) {
        const auto [at, w] = where[pick];
        const double start = rng.uniform(-3, 3), gap = rng.uniform(6, 16) * (M_PI / 180.0);
        Row env(TEXELS, 0.0);
        const long clumps = rng.randint(2, 5);
        for (long k = 0; k < clumps; k++) {
            const double s = std::exp(rng.gauss(0, 0.5));
            const double width = rng.uniform(1.5, 6) * (M_PI / 180.0);
            for (int j = 0; j < TEXELS; j++) {
                const double a = angle(phi[std::size_t(j)], start + double(k) * gap) / width;
                env[std::size_t(j)] += s * std::exp(-(a * a));
            }
        }
        for (int i = 0; i < TEXELS; i++)
            if (std::abs(r[std::size_t(i)] - at) < w + 0.012)
                for (int j = 0; j < TEXELS; j++)
                    tau2[std::size_t(j) * TEXELS + std::size_t(i)] *= std::clamp(env[std::size_t(j)], 0.03, 1.0);
    }
    const double sync = synchronous(v), info_outer = std::min(outer, w1);
    if (v("ring_spokes") > 0 && inner < sync && sync < info_outer) {
        std::vector<double> shade(tau2.size(), 0.0);
        const int count = int(8 + 30 * v("ring_spokes"));
        for (int s = 0; s < count; s++) {
            const double at = rng.uniform(-3.14, 3.14), half = rng.uniform(0.06, 0.25);
            const double shear = rng.uniform(-0.3, 0.3), wide = rng.uniform(0.8, 2.5) * (M_PI / 180.0);
            const double weight = rng.uniform(0.4, 1);
            for (int j = 0; j < TEXELS; j++)
                for (int i = 0; i < TEXELS; i++) {
                    const double dr = r[std::size_t(i)] - sync;
                    const double a = angle(phi[std::size_t(j)] - shear * dr, at) / wide, b = dr / half;
                    shade[std::size_t(j) * TEXELS + std::size_t(i)] += weight * std::exp(-(a * a) - b * b);
                }
        }
        for (std::size_t t = 0; t < tau2.size(); t++) {
            const double m = 1 - 0.45 * v("ring_spokes") * std::clamp(shade[t], 0.0, 1.0) * (tau2[t] > 0.1 ? 1.0 : 0.0);
            for (int k = 0; k < 3; k++)
                albedo2[t * 3 + std::size_t(k)] *= m;
        }
    }

    ring.size = TEXELS;
    ring.rgba.resize(tau2.size() * 4);
    auto byte = [](double x) { return (unsigned char)(x * 255 + 0.5); };   // rings.py's save()
    for (std::size_t t = 0; t < tau2.size(); t++) {
        for (int k = 0; k < 3; k++)
            ring.rgba[t * 4 + std::size_t(k)] = byte(srgb(albedo2[t * 3 + std::size_t(k)]));
        ring.rgba[t * 4 + 3] = byte(1 - std::exp(-tau2[t]));
    }
    ring.window_inner = w0;
    ring.window_outer = w1;
    ring.inner = inner;
    ring.outer = info_outer;
    ring.roche = limit;
    ring.ice = ice;
    ring.moons = out;
    return ring;
}

}   // namespace ecumene::flow
