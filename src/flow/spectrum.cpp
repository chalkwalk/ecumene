// See spectrum.hpp. Mirrors tools/spectra/model.py; tests/test_spectrum.cpp
// checks the two agree and that the test worlds match their measured colours.
#include "spectrum.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace ecumene::flow {
namespace {

#include "spectrum_data.inc"

constexpr double G_CONST = 6.674e-11, M_JUP = 1.898e27, AMU = 1.6605e-27, LOSCHMIDT = 2.687e25;
constexpr double BELT_SHARE = 0.35;     // of the disc
constexpr double DECKLESS_BAR = 30.0;   // "clear": no deck within reach, only gas

struct Family {
    const char *name;
    double t_cond;      // K: the deck's condensation temperature (where light stops)
    double albedo;      // the deck's
    double stain;       // chromophore on zones (optical depth at 400 nm)
    double belt_deck;   // belts: the deck's albedo, relative
    double belt_stain;  // belts: chromophore added
    double storm_deck, storm_stain;
};

// Methane and ammonia fitted (the ice giants' reflecting deck is the deeper
// H2S cloud, ~5-7 bar, as Irwin et al. 2022 find). Water and clear have no
// world to fit and take the physics alone: a white water deck with no
// chromophore (whose sources are ammonia and hydrocarbon photochemistry), and
// no deck within reach for "clear", which leaves Rayleigh's blue.
const Family FAMILIES[] = {
    {"methane", SPEC_METHANE_TC, SPEC_METHANE_A, SPEC_METHANE_S, 0.85, 0.0, 0.5, 0.0},
    {"ammonia", 148.0, SPEC_AMMONIA_A, SPEC_AMMONIA_S, SPEC_AMMONIA_BD, SPEC_AMMONIA_BS, 1.0,
     3 * SPEC_AMMONIA_BS},
    {"water", 270.0, SPEC_AMMONIA_A, 0.0, 0.85, 0.0, 0.7, 0.0},
    {"clear", 0.0, 0.0, 0.0, 1.0, 0.0, 1.0, 0.0},
};

const Family *find(const std::string &name)
{
    for (const Family &f : FAMILIES)
        if (name == f.name)
            return &f;
    return nullptr;
}

double methane_x(const SpectrumWorld &w)
{
    double mass = w.gravity * std::pow(w.radius_km * 1e3, 2) / G_CONST / M_JUP;
    return std::min(0.05, 5.4e-4 * 4.0 * std::pow(mass, -0.8));
}

double deck_pressure(const SpectrumWorld &w, const Family &f)
{
    if (f.t_cond <= 0)
        return DECKLESS_BAR;
    return std::pow(f.t_cond / w.t1bar, 1 / 0.29);
}

double cia(double lam)
{
    return 0.12 * std::exp(-0.5 * std::pow((lam - 640.0) / 14.0, 2)) +
           std::exp(-0.5 * std::pow((lam - 826.0) / 18.0, 2));
}

struct Layer {
    double r, t;
};

// An isotropic two-stream layer (Kubelka-Munk form), stable at any depth.
Layer two_stream(double tau, double w)
{
    double g1 = 2.0 - w, g2 = w;
    double k = std::sqrt(std::max(g1 * g1 - g2 * g2, 1e-12));
    double e = std::exp(-k * tau);
    double th = (1 - e * e) / (1 + e * e), sech = 2 * e / (1 + e * e);
    double den = k + g1 * th;
    return {g2 * th / den, k * sech / den};
}

double add(Layer top, double below) { return top.r + top.t * top.t * below / (1.0 - top.r * below); }

// The plane albedo at wavelength i of the grid.
double reflect(const SpectrumWorld &w, const Family &f, int i, double deck, double stain_add, double haze_mul)
{
    const double lam = SPEC_L0 + SPEC_DL * i;
    const double a0 = f.albedo * deck, s = f.stain + stain_add;
    const double pb = deck_pressure(w, f), ph = std::min(SPEC_PH, pb), x = methane_x(w);
    auto gas = [&](double p0, double p1, double &tr, double &tm) {
        double col = (p1 - p0) * 1e5 / (2.3 * AMU * w.gravity);
        double t_cia = SPEC_CIA * (p1 * p1 - p0 * p0) / w.gravity * (165.0 / w.t1bar) * cia(lam);
        tr = 1.2e-31 * col * std::pow(550.0 / lam, 4);
        tm = SPEC_CH4[i] * x * col / (LOSCHMIDT * 1e3) + t_cia;
    };
    double tr1, tm1, tr2, tm2;
    gas(0.0, ph, tr1, tm1);
    gas(ph, pb, tr2, tm2);
    double h = w.haze * haze_mul;
    double tau_h = SPEC_CH * h / (1.0 - std::min(h, 0.95));
    double dark = SPEC_KH * std::clamp((w.t1bar - SPEC_TC) / 40.0, 0.0, 1.0);
    double w_h = 1.0 - dark * std::exp(-(lam - 350.0) / SPEC_WH);
    const double gh = 0.6;
    double th_s = tau_h * (1 - w_h * gh), sc_h = th_s * w_h * (1 - gh) / (1 - w_h * gh);
    double t_chr = s * std::exp(-(lam - 400.0) / SPEC_WS);
    double tot1 = th_s + tr1 + tm1 + t_chr;
    Layer l1 = two_stream(tot1, (sc_h + tr1) / (tot1 + 1e-30));
    Layer l2 = two_stream(tr2 + tm2 + 1e-12, tr2 / (tr2 + tm2 + 1e-30));
    return add(l1, add(l2, a0));
}

double gauss(double x, double m, double s1, double s2)
{
    double t = (x - m) / (x < m ? s1 : s2);
    return std::exp(-0.5 * t * t);
}

// The observer's weights on the grid, sunlight included, as linear sRGB with
// a white reflector giving (1, 1, 1).
struct Observer {
    std::vector<std::array<double, 3>> w;
    Observer()
    {
        const double M[3][3] = {{3.2406, -1.5372, -0.4986}, {-0.9689, 1.8758, 0.0415}, {0.0557, -0.2040, 1.0570}};
        w.resize(SPEC_N);
        std::array<double, 3> white{};
        for (int i = 0; i < SPEC_N; i++) {
            double l = SPEC_L0 + SPEC_DL * i;
            double x = 1.056 * gauss(l, 599.8, 37.9, 31.0) + 0.362 * gauss(l, 442.0, 16.0, 26.7) -
                       0.065 * gauss(l, 501.1, 20.4, 26.2);
            double y = 0.821 * gauss(l, 568.8, 46.9, 40.5) + 0.286 * gauss(l, 530.9, 16.3, 31.1);
            double z = 1.217 * gauss(l, 437.0, 11.8, 36.0) + 0.681 * gauss(l, 459.0, 26.0, 13.8);
            double lm = l * 1e-9;
            double sun = 1 / (std::pow(lm, 5) * (std::exp(6.62607e-34 * 2.998e8 / (lm * 1.381e-23 * 5778)) - 1));
            for (int c = 0; c < 3; c++) {
                w[std::size_t(i)][std::size_t(c)] = (M[c][0] * x + M[c][1] * y + M[c][2] * z) * sun;
                white[std::size_t(c)] += w[std::size_t(i)][std::size_t(c)];
            }
        }
        for (auto &row : w)
            for (int c = 0; c < 3; c++)
                row[std::size_t(c)] /= white[std::size_t(c)];
    }
};

const Observer &observer()
{
    static const Observer o;
    return o;
}

std::array<double, 3> colour(const SpectrumWorld &w, const Family &f, double deck, double stain_add,
                             double haze_mul)
{
    std::array<double, 3> c{};
    const Observer &o = observer();
    for (int i = 0; i < SPEC_N; i++) {
        double r = reflect(w, f, i, deck, stain_add, haze_mul);
        for (std::size_t k = 0; k < 3; k++)
            c[k] += o.w[std::size_t(i)][k] * r;
    }
    for (double &v : c)
        v = std::clamp(v, 0.0, 1.0);
    return c;
}

}   // namespace

bool spectrum_family(const std::string &family) { return find(family) != nullptr; }

int spectrum_samples() { return SPEC_N; }

SpectrumColours spectrum_colours(const SpectrumWorld &w, const std::string &family)
{
    const Family *f = find(family);
    if (!f)
        throw std::invalid_argument("no spectrum model for cloud family " + family);
    SpectrumColours out;
    out.zone = colour(w, *f, 1.0, 0.0, 1.0);
    out.belt = colour(w, *f, f->belt_deck, f->belt_stain, 1.0);
    out.pole = colour(w, *f, 1.0, 0.0, 2.0);   // polar stratospheric haze
    out.storm = colour(w, *f, f->storm_deck, f->storm_stain, 1.0);
    return out;
}

std::array<double, 3> spectrum_disc_rgb(const SpectrumWorld &w, const std::string &family)
{
    SpectrumColours c = spectrum_colours(w, family);
    std::array<double, 3> d;
    for (std::size_t k = 0; k < 3; k++)
        d[k] = ((1 - BELT_SHARE) * c.zone[k] + BELT_SHARE * c.belt[k]) * 2.0 / 3.0;
    return d;
}

}   // namespace ecumene::flow
