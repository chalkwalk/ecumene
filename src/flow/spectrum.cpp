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

enum class ModelKind { Giant, Alkali, Silicate, Sulfuric, Hydrocarbon };

struct Family {
    const char *name;
    ModelKind kind;
    double t_cond;      // K: the deck's condensation temperature (where light stops)
    double albedo;      // the deck's
    double stain;       // chromophore on zones (optical depth at 400 nm)
    double belt_deck;   // belts: the deck's albedo, relative
    double belt_stain;  // belts: chromophore/absorber added
    double storm_deck, storm_stain;
};

// Methane and ammonia fitted to Karkoschka (1994) (the ice giants' reflecting
// deck is the deeper H2S cloud, ~5-7 bar, as Irwin et al. 2022 find). Water
// and clear take the H2/He physics alone. Alkali (Sudarsky Class IV: deep deck
// under P^2 pressure-broadened Na 589 nm & K 768 nm wings), silicate (Class V:
// high enstatite/iron mineral deck above thin gas), sulfuric (Venus: thick
// conservative H2SO4 droplets + UV/blue absorber < 500 nm under CO2), and
// hydrocarbon (Titan: N2 + 3% CH4 + tholin haze fitted to Karkoschka 1994).
const Family FAMILIES[] = {
    {"methane",     ModelKind::Giant,       SPEC_METHANE_TC, SPEC_METHANE_A, SPEC_METHANE_S, 0.85, 0.0, 0.5, 0.0},
    {"ammonia",     ModelKind::Giant,       148.0, SPEC_AMMONIA_A, SPEC_AMMONIA_S, SPEC_AMMONIA_BD, SPEC_AMMONIA_BS, 1.0,
     3 * SPEC_AMMONIA_BS},
    // Over water cloud there is still ammonia, and from ~250 K sulphur (Gao et al.
    // 2017), for sunlight to make its stains of; in belts, as on Jupiter. Three quarters of his: ours.
    {"water",       ModelKind::Giant,       270.0, SPEC_AMMONIA_A, 0.0, 0.85, 0.75 * SPEC_AMMONIA_BS, 0.85, SPEC_AMMONIA_BS},
    {"clear",       ModelKind::Giant,       0.0, 0.0, 0.0, 1.0, 0.0, 1.0, 0.0},
    {"alkali",      ModelKind::Alkali,      1600.0, 0.14, 1.0, 0.50, 1.2, 1.5, -0.6},
    {"silicate",    ModelKind::Silicate,    1700.0, 0.76, 0.38, 0.62, 0.65, 1.15, 0.25},
    {"sulfuric",    ModelKind::Sulfuric,    230.0, 0.96, 0.0, 0.90, 0.035, 0.95, 0.02},
    {"hydrocarbon", ModelKind::Hydrocarbon, 94.0, 0.15, 0.0, 0.75, 0.12, 0.65, 0.18},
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

// Steam's absorption, optical depth a centimetre of water (thin limit of Bird
// and Riordan 1986, SPECTRL2: 0.2385 a). Their bands at 593, 697 and 723 nm;
// too weak for Earth's sky to need them, but not for bars of steam, those at
// 443 to 570 and 650 nm and the wings between are ours, rounded.
double steam_per_cm(double lam)
{
    const double bands[][3] = {{443, 7, 1.5e-4}, {505, 6, 4e-4}, {545, 6, 3e-4}, {570, 6, 7e-4}, {593, 7, 0.075},
                               {650, 8, 0.012}, {697, 8, 0.016}, {723, 8, 2.5}};
    double a = 3e-5 * std::exp((lam - 450) / 60);
    for (const auto &b : bands)
        a += b[2] * std::exp(-0.5 * std::pow((lam - b[0]) / b[1], 2));
    return 0.2385 * a;
}

// The plane albedo at wavelength i of the grid.
double reflect(const SpectrumWorld &w, const Family &f, int i, double deck, double stain_add, double haze_mul)
{
    const double lam = SPEC_L0 + SPEC_DL * i;
    const double g = std::max(w.gravity, 0.2);
    const double h = std::clamp(w.haze * haze_mul, 0.0, 0.95);

    if (f.kind == ModelKind::Hydrocarbon) {
        // Titan-like N2 + 3% CH4 atmosphere with photochemical tholin haze
        // (kh_th = 0.95, wh_th = 113.5 nm, tau_s = 4.89 fitted to Karkoschka 1994).
        const double pb = 1.5;
        const double col = pb * 1e5 / (28.0 * AMU * g);
        const double tr = 5.4e-31 * col * std::pow(550.0 / lam, 4);
        const double tm = SPEC_CH4[i] * 0.03 * col / (LOSCHMIDT * 1e3);
        const double tau_h = 4.89 * h / (1.0 - h);
        const double w_h = std::clamp(1.0 - (0.95 + stain_add) * std::exp(-(lam - 350.0) / 113.53), 0.05, 0.995);
        const double gh = 0.55;
        const double th_s = tau_h * (1.0 - w_h * gh), sc_h = th_s * w_h * (1.0 - gh) / (1.0 - w_h * gh);
        const double tot = th_s + tr + tm;
        Layer l1 = two_stream(tot, (sc_h + tr) / (tot + 1e-30));
        return add(l1, f.albedo * deck);
    }

    if (f.kind == ModelKind::Sulfuric) {
        // Venus-like CO2 atmosphere over thick conservative H2SO4 droplets
        // with an upper-cloud UV/blue absorber (< 500 nm; Pollack et al. 1980).
        const double col = 0.08 * 1e5 / (44.0 * AMU * g);
        const double tr = 1.1e-30 * col * std::pow(550.0 / lam, 4);
        const double tau_c = 60.0 + 15.0 * h;
        const double dl = std::max(lam - 360.0, 0.0) / 95.0;
        const double abs_uv = (0.004 + 0.008 * h + std::max(stain_add, 0.0)) * std::exp(-dl * dl);
        const double w_c = std::clamp(0.9998 - abs_uv, 0.2, 0.9998);
        const double gc = 0.72;
        const double tc_s = tau_c * (1.0 - w_c * gc), sc_c = tc_s * w_c * (1.0 - gc) / (1.0 - w_c * gc);
        const double tot = tc_s + tr;
        Layer l1 = two_stream(tot, (sc_c + tr) / (tot + 1e-30));
        return add(l1, f.albedo * deck);
    }

    if (f.kind == ModelKind::Alkali) {
        // Sudarsky Class IV: deep Fe/silicate deck (~10 bar) under H2/He with
        // P^2 pressure-broadened neutral Na I (589.3 nm) and K I (768.2 nm)
        // resonance wings (Sudarsky et al. 2000).
        const double pb = 10.0;
        const double col = pb * 1e5 / (2.3 * AMU * g);
        const double tr = 1.2e-31 * col * std::pow(550.0 / lam, 4);
        const double na = 1.0 / ((lam - 589.3) * (lam - 589.3) + 85.0 * 85.0);
        const double ki = 0.7 / ((lam - 768.2) * (lam - 768.2) + 95.0 * 95.0);
        const double alk_mul = std::max(f.stain + stain_add, 0.15);
        const double t_alk = alk_mul * (pb * pb / 100.0) * (20.0 / g) * (6.5e4 * na + 4.5e4 * ki);
        const double tau_h = 0.6 * h;
        const double w_h = std::clamp(0.55 - 0.20 * std::exp(-(lam - 350.0) / 140.0), 0.1, 0.85);
        const double tot = tr + t_alk + tau_h;
        Layer l1 = two_stream(tot, (tr + tau_h * w_h) / (tot + 1e-30));
        return add(l1, f.albedo * deck);
    }

    if (f.kind == ModelKind::Silicate) {
        // Sudarsky Class V: high enstatite/forsterite/Fe mineral cloud deck
        // (~0.18 bar) above most alkali gas (P^2 wings negligible); iron oxides
        // gently absorb toward the blue.
        const double pb = std::clamp(0.18 * std::pow(1700.0 / std::max(w.t1bar, 800.0), 1.5), 0.05, 0.6);
        const double col = pb * 1e5 / (2.3 * AMU * g);
        const double tr = 1.2e-31 * col * std::pow(550.0 / lam, 4);
        const double na = 1.0 / ((lam - 589.3) * (lam - 589.3) + 45.0 * 45.0);
        const double ki = 0.6 / ((lam - 768.2) * (lam - 768.2) + 55.0 * 55.0);
        const double t_alk = (pb * pb / 100.0) * (20.0 / g) * (6.5e4 * na + 4.5e4 * ki);
        const double a_deck =
            std::clamp(f.albedo * deck * std::exp(-(f.stain + stain_add) * std::exp(-(lam - 380.0) / 140.0)), 0.05, 0.95);
        const double tot = tr + t_alk + 1e-12;
        Layer l1 = two_stream(tot, tr / (tot + 1e-30));
        return add(l1, a_deck);
    }

    const double a0 = f.albedo * deck, s = w.air.organic * (f.stain + stain_add);
    const double pb = deck_pressure(w, f), ph = std::min(SPEC_PH, pb), x = w.air.hydrogen * methane_x(w) + w.air.methane;
    auto gas = [&](double p0, double p1, double &tr, double &tm) {
        double col = (p1 - p0) * 1e5 / (w.air.molar_mass * AMU * g);
        double t_cia = w.air.hydrogen * SPEC_CIA * (p1 * p1 - p0 * p0) / g * (165.0 / w.t1bar) * cia(lam);
        tr = 1.2e-31 * w.air.rayleigh * (w.air.molar_mass / 2.3) * col * std::pow(550.0 / lam, 4);
        tm = SPEC_CH4[i] * x * col / (LOSCHMIDT * 1e3) + t_cia;
        // Over a cloud there is hardly any steam left: it is what the cloud is made of.
        if (f.t_cond <= 0)
            tm += w.air.vapour * (p1 - p0) * 1e5 / g / 10 * steam_per_cm(lam);   // 10 kg/m^2 is 1 cm
    };
    double tr1, tm1, tr2, tm2;
    gas(0.0, ph, tr1, tm1);
    gas(ph, pb, tr2, tm2);
    double tau_h = SPEC_CH * h / (1.0 - h);
    double dark = w.air.organic * SPEC_KH * std::clamp((w.t1bar - SPEC_TC) / 40.0, 0.0, 1.0);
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
    // Sinking air dries the belts, and the gaps in their cloud show the clear
    // gas far below, blue (as Jupiter's clearings do, there over a lower deck).
    // Clear giants keep a little cloud where air rises, thin and pale: salts
    // (KCl, ZnS, Na2S; Morley et al. 2012), here from 450 to 1000 K. Shares ours.
    auto over = [](std::array<double, 3> a, const std::array<double, 3> &b, double share) {
        for (std::size_t k = 0; k < 3; k++)
            a[k] += (b[k] - a[k]) * share;
        return a;
    };
    if (family == "water") {
        out.clear = colour(w, *find("clear"), 1.0, 0.0, 1.0);
        out.belt = over(out.belt, out.clear, std::max(0.4 * w.air.hydrogen, 0.7 * w.air.vapour));
    }
    if (family == "clear") {
        const double up = std::clamp((w.t1bar - 450) / 150, 0.0, 1.0), down = std::clamp((1000 - w.t1bar) / 150, 0.0, 1.0);
        out.zone = over(out.zone, {0.85, 0.83, 0.78}, 0.4 * std::min(up, down) * w.air.hydrogen);
    }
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
