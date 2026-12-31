#include "flow/giant.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <functional>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <sstream>
#include <stdexcept>

#include "flow/pyrandom.hpp"
#include "flow/spectrum.hpp"

// Compiled with -ffp-contract=off (CMakeLists.txt): every operation rounds as
// Python's does, so the options match new_planet.py's to the last digit.

namespace ecumene::flow {

const std::vector<GiantParam> &giant_params()
{
    // Generated from new_planet.py's PARAMS (and rings.py's): key, default,
    // default is an int, realistic range, wild range, a count, a ring parameter, effect.
    static const std::vector<GiantParam> params = {
    {"radius_km", 70000, true, 22000, 90000, 15000, 150000, false, false, "Size. Larger: more jets, smaller eddies."},
    {"rotation_h", 10, true, 9, 18, 5, 40, false, false, "Day length. Faster: more jets, smaller eddies."},
    {"gravity", 20, true, 8, 30, 3, 60, false, false, "m/s^2. Sets relief scale."},
    {"temperature", 150, true, 60, 400, 50, 2000, false, false, "Kelvin at the 1 bar level, about the cloud tops. Picks the cloud family and, with gravity, size and haze, its colours (spectrum model); warmer gives larger eddies."},
    {"jets", 0, true, 0, 0, 0, 0, true, false, "Prograde jets per hemisphere off the equator; 0: from the Rhines scale. 1 to 10."},
    {"jet_speed", 120, true, 60, 300, 30, 700, false, false, "m/s, off-equator jets. Faster: fewer, stronger jets."},
    {"equator", 0.8, false, -2, 3, -4, 5, false, false, "Equatorial wind as a multiple of jet_speed; negative is retrograde."},
    {"equator_width", 14, true, 8, 30, 5, 40, false, false, "Degrees, the equatorial jet's half width."},
    {"jet_retro", 0.5, false, 0.2, 0.8, 0, 1, false, false, "Westward flow between jets, as a fraction of the jet."},
    {"jet_decay", 0.5, false, 0.2, 0.8, 0, 1, false, false, "How much weaker jets are towards the poles."},
    {"jet_jitter", 0.25, false, 0.1, 0.4, 0, 0.6, false, false, "Irregularity of jet spacing and strength."},
    {"asymmetry", 0.2, false, 0, 0.4, 0, 1, false, false, "0: hemispheres alike; 1: unrelated."},
    {"hue", 0, true, -12, 12, -180, 180, false, false, "Degrees added to the family's hue. Native mode: rotates the physical colours (0)."},
    {"saturation", 1, true, 0.7, 1.3, 0.3, 2, false, false, "Multiplies colour saturation. Native mode: the departure from the physical colours (1)."},
    {"palette_contrast", 1, false, 0.8, 1.25, 0.3, 3, false, false, "Spreads the palette's lightness about its middle: above 1 bolder bands and darker storms. 1: the physical colours. Native mode only."},
    {"palette_gamma", 1, false, 0.8, 1.25, 0.4, 2.5, false, false, "Bends the palette's lightness: above 1 darker mid-tones, below 1 paler. 1: the physical colours. Native mode only."},
    {"band_contrast", 0.7, false, 0.1, 1, 0, 1, false, false, "Zones to belts: 0 one colour, 1 the family's full difference. Realistic draws stay above 0.2, water above 0.35."},
    {"band_variety", 0.4, false, 0.1, 0.7, 0, 1, false, false, "How much bands differ from each other, by seed."},
    {"polar_dark", 0.5, false, 0.1, 0.8, 0, 1, false, false, "How far the poles go to the family's polar colour."},
    {"haze", 0.2, false, 0, 0.7, 0, 0.9, false, false, "A veil above the clouds: washes out colour and contrast and hides fine detail."},
    {"haze_scale", 0.02, false, 0.006, 0.05, 0.004, 0.1, false, false, "Radians. Detail finer than this goes under the haze; set by the haze's height."},
    {"patchiness", 0.08, false, 0.03, 0.14, 0.01, 0.25, false, false, "Large patches in the starting colours."},
    {"detail", 0.6, false, 0.35, 0.8, 0.2, 1, false, false, "Colour variation within a band, at all scales."},
    {"clumping", 0.01, false, 0, 0.03, 0, 0.08, false, false, "Colours stay in dense patches rather than mix out. Above 0.03: pepper grain, worse at low --res."},
    {"turbulence", 0.75, false, 0.5, 0.9, 0.2, 1, false, false, "Strength of the forcing that makes eddies: 0.4 a calm, zonal world of fine bands (Saturn), 0.75 turbulent belts (Jupiter); four times steeper below 0.75."},
    {"eddy_size", 1, true, 0.6, 2.5, 0.4, 4, false, false, "Scale of the eddies: above 1 fewer and larger, so a coarser texture everywhere."},
    {"eddy_tail", 0.5, false, 0.1, 0.9, 0, 1, false, false, "Eddies from alike in size to a few big among many small."},
    {"intermittency", 0.6, false, 0.3, 0.9, 0, 1, false, false, "Calm stretches between outbreaks."},
    {"activity", 0.5, false, 0.2, 0.8, 0, 1, false, false, "Strength and rate of convective plumes."},
    {"plume_bright", 0.7, false, 0.5, 1, 0, 1, false, false, "Fraction of plumes that are bright."},
    {"vortices", 40, true, 8, 70, 0, 100, true, false, "Small ovals."},
    {"oval_white", 0.4, false, 0.15, 0.6, 0, 1, false, false, "Ovals from the band's colour to white."},
    {"storms", 1, true, 0, 3, 0, 24, true, false, "Large storms. Many small ones with a small storm_scale make a swarm."},
    {"storm_scale", 1, true, 0.4, 2, 0.2, 3.5, false, false, "Storm size, in units of 2.5 deformation radii, capped by the band width and storm_max."},
    {"storm_max", 0.15, false, 0.1, 0.16, 0.1, 0.3, false, false, "Largest storm half height, radians."},
    {"storm_spread", 0.3, false, 0, 0.7, 0, 1, false, false, "How much storms on one planet differ in size."},
    {"storm_aspect", 1.8, false, 1.2, 2.6, 1, 3.5, false, false, "Storms' long axis over short."},
    {"storm_life", 0, true, 25, 120, 15, 200, false, false, "Model time, of 40 run; storms form, fade and reappear. 0: for ever."},
    {"storm_tint", 0.1, false, 0, 0.3, 0, 0.5, false, false, "Brightness differences between storms."},
    {"storm_tone", -0.3, false, -1, 1, -1, 1, false, false, "Storm colour from the planet's own bands: -1 a darker, richer belt, +1 a paler zone."},
    {"storm_chroma", 0.3, false, 0, 0.6, 0, 1, false, false, "How far storms go to the cloud family's chromophore colour; less on low-contrast planets."},
    {"ink_fade", 30, true, 15, 60, 10, 150, false, false, "Model time for what storms shed to take the band's colour. Long: ink stains."},
    {"storm_spiral", 0.3, false, 0.05, 0.5, 0, 0.7, false, false, "Contrast of the eddies stirred up inside storms: patches of thicker and thinner cloud."},
    {"oval_size", 1, true, 0.6, 1.8, 0.4, 2.5, false, false, "Multiplies the small ovals' radii."},
    {"oval_tail", 1, true, 0.3, 1, 0, 1, false, false, "Ovals from alike in size to a power law."},
    {"outbreaks", 0, true, 0, 1, 0, 3, true, false, "Bright heads lagging a jet, trailing a wake along it."},
    {"dark_spots", 0, true, 0, 1, 0, 3, true, false, "Fading dark ovals with a bright companion."},
    {"wave_trains", 0, true, 0, 2, 0, 4, true, false, "Chevrons or festoons along jets."},
    {"wave_number", 0, true, 0, 0, 0, 0, true, false, "Waves round the planet in a train; 0: 8 to 24 by seed. 1 or 2 make a planetary Y or C."},
    {"y_wave", 0, true, 0, 0, 0, 0.5, false, false, "A planetary sideways Y of dark absorber, for veiled worlds. Venus shows it in ultraviolet; above 0 is an enhanced view."},
    {"polar_north", 0, true, 0, 3, 0, 3, true, false, "0 banded, 1 polygon wave, 2 ring of cyclones, 3 calm cap."},
    {"polar_south", 0, true, 0, 3, 0, 3, true, false, "As polar_north."},
    {"cirrus", 0.3, false, 0, 0.8, 0, 1, false, false, "High white cloud above the deck, thresholded at 4 - 2 x this deviations."},
    {"day_night", 0, true, 0, 0, 0, 1, false, false, "A locked giant's day against its night: heat drives the flow from one to the other, clouds clear by day and gather by night. 0: none."},
    {"rings", 0, true, 0, 0, 0, 1, true, true, "1: this planet has a ring. Drawn with chance 0.4."},
    {"ring_tau", 0.8, false, 0.03, 2.5, 0.01, 5, false, true, "Typical optical depth: 0.01 a ghost, 1 half hides what is behind it, 3 opaque."},
    {"ring_inner", 1.3, false, 1.15, 1.9, 1.05, 2.8, false, true, "Inner edge, planet radii. In the lab anything inside 1.54 is cut."},
    {"ring_width", 0.8, false, 0.3, 1, 0.1, 1, false, true, "Outer edge, as a share of the way from the inner edge to the Roche limit."},
    {"ring_ice", -1, true, -1, -1, -1, -1, false, true, "Ice fraction, 0 to 1; sets colour and density, so the Roche limit. -1: from temperature."},
    {"ring_age", 1, true, 0.02, 4.5, 0.01, 8, false, true, "Gyr. Older is darker and redder or greyer, most where thin."},
    {"ring_moons", 3, true, 1, 6, 0, 9, true, true, "Moons near the ring. Each cuts gaps; moonlets inside the ring cut lanes."},
    {"ring_moon_mass", 2e-07, false, 1e-09, 1e-06, 1e-10, 1e-05, false, true, "Largest moon over the planet, by mass. Heavier cuts wider."},
    {"ring_fill", 0.7, false, 0, 1, 0, 1, false, true, "1: a broad sheet with gaps; 0: separate narrow ringlets."},
    {"ring_count", 10, true, 3, 25, 1, 60, true, true, "Ringlets, where ring_fill is low; regions of the sheet, where high."},
    {"ring_texture", 0.5, false, 0.2, 0.9, 0, 1, false, true, "Fine irregular structure of a dense sheet (viscous instabilities)."},
    {"ring_dust", 0.1, false, 0, 0.5, 0, 1, false, true, "Strength of faint dust rings beyond the sheet."},
    {"ring_arcs", 0, true, 0, 3, 0, 6, true, true, "Ringlets broken into clumped arcs. Needs the patched lab."},
    {"ring_spokes", 0.3, false, 0, 1, 0, 1, false, true, "Dark radial spokes at synchronous orbit, if that lies in the ring. Needs the patched lab."},
    {"ring_stain", 0, true, -1, 1, -1, 1, false, true, "What darkens it: -1 grey carbon, +1 red organics."},
    };
    return params;
}

namespace {

// What the derivation draws: Python's random(), uniform(), randint() and
// choice(), over a generator's random() and below(n).
class Random {
  public:
    virtual ~Random() = default;
    virtual double random() = 0;
    virtual uint32_t below(uint32_t n) = 0;   // in [0, n)
    double uniform(double a, double b) { return a + (b - a) * random(); }
    long randint(long a, long b) { return a + below(uint32_t(b - a + 1)); }
    template <class T> T choice(const std::vector<T> &v) { return v[below(uint32_t(v.size()))]; }
};

// SplitMix64: small, fast and well mixed; Ecumene's own.
class NativeRandom : public Random {
  public:
    explicit NativeRandom(uint32_t seed) : state_(0x45637563756d656eULL ^ seed) {}
    double random() override { return double(next() >> 11) * (1.0 / 9007199254740992.0); }
    uint32_t below(uint32_t n) override
    {
        if (n <= 1)
            return 0;
        uint32_t limit = UINT32_MAX - UINT32_MAX % n;
        uint32_t r;
        do
            r = uint32_t(next() >> 32);
        while (r >= limit);
        return r % n;
    }

  private:
    uint64_t next()
    {
        uint64_t z = (state_ += 0x9e3779b97f4a7c15ULL);
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        return z ^ (z >> 31);
    }
    uint64_t state_;
};

// Python's random.Random (pyrandom.hpp), as a Random.
class PythonRandom : public Random {
  public:
    explicit PythonRandom(uint32_t seed) : py_(seed) {}
    double random() override { return py_.random(); }
    uint32_t below(uint32_t n) override { return py_.below(n); }

  private:
    PyRandom py_;
};

// Python's repr() of a float.
std::string py_repr(double x)
{
    if (x == 0)
        return std::signbit(x) ? "-0.0" : "0.0";
    char buf[64];
    auto res = std::to_chars(buf, buf + sizeof buf, x, std::chars_format::scientific);
    std::string s(buf, res.ptr);
    std::string sign;
    if (s[0] == '-') {
        sign = "-";
        s = s.substr(1);
    }
    std::size_t e = s.find('e');
    int exp10 = std::atoi(s.c_str() + e + 1);
    std::string digits = s.substr(0, e);
    digits.erase(std::remove(digits.begin(), digits.end(), '.'), digits.end());
    int len = int(digits.size()), decpt = exp10 + 1;
    std::string out;
    if (decpt <= -4 || decpt > 16) {
        out = digits.substr(0, 1);
        if (len > 1)
            out += "." + digits.substr(1);
        char eb[16];
        std::snprintf(eb, sizeof eb, "e%c%02d", exp10 < 0 ? '-' : '+', std::abs(exp10));
        out += eb;
    } else if (decpt <= 0) {
        out = "0." + std::string(std::size_t(-decpt), '0') + digits;
    } else if (decpt >= len) {
        out = digits + std::string(std::size_t(decpt - len), '0') + ".0";
    } else {
        out = digits.substr(0, std::size_t(decpt)) + "." + digits.substr(std::size_t(decpt));
    }
    return sign + out;
}

// Python's round(x, n).
double py_round(double x, int n)
{
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.*f", n, x);
    return std::strtod(buf, nullptr);
}

std::string fmt(const char *f, double x)
{
    char buf[64];
    std::snprintf(buf, sizeof buf, f, x);
    return buf;
}

// Python's x % m for floats.
double py_mod(double x, double m)
{
    double r = std::fmod(x, m);
    if (r != 0) {
        if ((m < 0) != (r < 0))
            r += m;
    } else {
        r = std::copysign(0.0, m);
    }
    return r;
}

constexpr double DEG = M_PI / 180.0;   // math.radians
constexpr double R_GAS = 8314.0, MEAN_MOLECULAR_WEIGHT = 2.3, DEFORM_FACTOR = 0.85;

struct Family {
    const char *name;
    double top;
    const char *zone, *belt, *pole, *storm;
    double bond;
};
const Family FAMILIES[] = {
    {"methane", 100, "a4d4dc", "6fa6c8", "8fbfd4", "2a4f8f", 0.30},
    {"ammonia", 200, "e6dcc6", "a87f58", "8f8a80", "b8603c", 0.42},
    {"water", 350, "e6e4dc", "a9a49a", "c0c0bc", "8a8078", 0.60},
    {"clear", 900, "5a86c8", "2f4f98", "3a5aa0", "1c2f70", 0.12},
    {"alkali", 1400, "6a5a50", "2e2622", "3a3230", "c86a30", 0.05},
    {"silicate", 99999, "c8b890", "8a6a48", "706858", "e0a060", 0.45},
    {"sulfuric", -1, "f0e4c8", "b89c68", "e2d8c4", "b8a070", 0.76},
    {"hydrocarbon", -1, "d89a4c", "a8702f", "b9843e", "8a5a28", 0.22},
};

using RGB = std::array<double, 3>;

RGB rgb(const char *hex)
{
    RGB c;
    for (int i = 0; i < 3; i++)
        c[std::size_t(i)] = std::stoi(std::string(hex + 2 * i, 2), nullptr, 16) / 255.0;
    return c;
}

RGB mix(const RGB &a, const RGB &b, double t)
{
    return {a[0] * (1 - t) + b[0] * t, a[1] * (1 - t) + b[1] * t, a[2] * (1 - t) + b[2] * t};
}

// A cloud family's colours (sRGB, before the hue and saturation adjustment)
// and Bond albedo: one family's, or a blend of two across a boundary.
struct Palette {
    RGB zone, belt, pole, storm;
    double bond = 0;
    std::string name;   // the family, or the one with the larger share of a blend
    bool veiled = false;
    RGB haze = {1, 1, 1};   // native: the haze filter, as NativeColours
    // How much the haze key brightens the map's mean (new_planet.py: 0.4); the
    // spectrum model's mean already has its haze, and is not capped at 0.72.
    double haze_bright = 0.4, bond_cap = 0.72;
    RGB clear = {0, 0, 0};   // native water: its gas without cloud
    double clear_bright = 0; // the same, as an albedo
};

RGB rgb(const char *hex);

Palette family_palette(const Family &f)
{
    return Palette{rgb(f.zone), rgb(f.belt), rgb(f.pole), rgb(f.storm), f.bond, f.name, f.top < 0};
}

// Ecumene's own choice of family by temperature: each boundary is crossed
// over a band of +-FAMILY_BLEND in log temperature (about +-10%), so the
// colours change smoothly where new_planet.py switches.
constexpr double FAMILY_BLEND = 0.1;
constexpr double EQUATOR_BAND = 0.5;

RGB encode_srgb(const std::array<double, 3> &lin)
{
    RGB c;
    for (std::size_t i = 0; i < 3; i++) {
        double v = std::clamp(lin[i], 0.0, 1.0);
        c[i] = v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - 0.055;
    }
    return c;
}

// Native mode: a family's colours from the spectrum model where it has one
// (the colours an eye would see on this world), else from the tables.
Palette physical_palette(const Family &f, const SpectrumWorld &w)
{
    Palette p = family_palette(f);
    if (!spectrum_family(f.name))
        return p;
    SpectrumColours c = spectrum_colours(w, f.name);
    p.zone = encode_srgb(c.zone), p.belt = encode_srgb(c.belt);
    p.pole = encode_srgb(c.pole), p.storm = encode_srgb(c.storm);
    p.clear = encode_srgb(c.clear);
    p.clear_bright = 0.2126 * c.clear[0] + 0.7152 * c.clear[1] + 0.0722 * c.clear[2];
    p.haze = {1, 1, 1};   // the model has the haze in it
    // the map's mean: the disc's mix of zones and belts, as a plane albedo
    std::array<double, 3> disc = spectrum_disc_rgb(w, f.name);
    p.bond = 1.5 * (0.2126 * disc[0] + 0.7152 * disc[1] + 0.0722 * disc[2]);
    p.haze_bright = 0, p.bond_cap = 0.95;
    return p;
}

Palette blended_palette(double temperature, const std::function<Palette(const Family &)> &family_pal)
{
    const int n = 6;   // the families temperature picks, coolest first
    Palette p = family_pal(FAMILIES[0]);
    double best = 0, share_prev = 1;
    int best_k = 0;
    for (int k = 0; k + 1 < n; k++) {
        double x = std::log(temperature / FAMILIES[k].top) / FAMILY_BLEND;
        double t = std::clamp((x + 1) / 2, 0.0, 1.0);
        t = t * t * (3 - 2 * t);
        Palette a = family_pal(FAMILIES[k]), b = family_pal(FAMILIES[k + 1]);
        for (int c = 0; c < 3; c++) {
            std::size_t i = std::size_t(c);
            p.zone[i] += t * (b.zone[i] - a.zone[i]);
            p.belt[i] += t * (b.belt[i] - a.belt[i]);
            p.pole[i] += t * (b.pole[i] - a.pole[i]);
            p.storm[i] += t * (b.storm[i] - a.storm[i]);
            p.haze[i] += t * (b.haze[i] - a.haze[i]);
        }
        p.bond += t * (b.bond - a.bond);
        p.haze_bright += t * (b.haze_bright - a.haze_bright);
        p.bond_cap += t * (b.bond_cap - a.bond_cap);
        // the share of family k is (previous t) - t
        double share = share_prev - t;
        if (share > best)
            best = share, best_k = k;
        share_prev = t;
    }
    if (share_prev > best)
        best_k = n - 1;
    p.name = FAMILIES[best_k].name;
    return p;
}

std::string hex(const RGB &c)
{
    char buf[8];
    std::snprintf(buf, sizeof buf, "%02x%02x%02x", int(c[0] * 255 + 0.5), int(c[1] * 255 + 0.5),
                  int(c[2] * 255 + 0.5));
    return buf;
}

RGB rgb_to_hsv(const RGB &c)
{
    double r = c[0], g = c[1], b = c[2];
    double maxc = std::max({r, g, b}), minc = std::min({r, g, b});
    double rangec = maxc - minc, v = maxc;
    if (minc == maxc)
        return {0.0, 0.0, v};
    double s = rangec / maxc;
    double rc = (maxc - r) / rangec, gc = (maxc - g) / rangec, bc = (maxc - b) / rangec;
    double h;
    if (r == maxc)
        h = bc - gc;
    else if (g == maxc)
        h = 2.0 + rc - bc;
    else
        h = 4.0 + gc - rc;
    h = py_mod(h / 6.0, 1.0);
    return {h, s, v};
}

RGB hsv_to_rgb(double h, double s, double v)
{
    if (s == 0.0)
        return {v, v, v};
    long i = long(h * 6.0);
    double f = (h * 6.0) - double(i);
    double p = v * (1.0 - s), q = v * (1.0 - s * f), t = v * (1.0 - s * (1.0 - f));
    i = ((i % 6) + 6) % 6;
    switch (i) {
    case 0: return {v, t, p};
    case 1: return {q, v, p};
    case 2: return {p, v, t};
    case 3: return {p, q, v};
    case 4: return {t, p, v};
    default: return {v, p, q};
    }
}

std::vector<double> smooth(std::vector<double> xs, int n)
{
    for (int k = 0; k < n; k++) {
        std::vector<double> o;
        o.push_back(xs.front());
        for (std::size_t i = 1; i + 1 < xs.size(); i++)
            o.push_back((xs[i - 1] + 2 * xs[i] + xs[i + 1]) / 4);
        o.push_back(xs.back());
        xs = std::move(o);
    }
    return xs;
}

// A description's value as Python holds it: a float, or an int default.
struct Value {
    double v;
    bool is_int;
    std::string str() const { return is_int ? std::to_string(long(v)) : py_repr(v); }
};

using Stop = std::pair<double, double>;

class Derivation {
  public:
    // The draws, by purpose. new_planet.py draws everything from one stream
    // (pass the same generator for all, and compat); Ecumene gives each
    // purpose its own, so that a change in one (another jet, another band)
    // does not reshuffle the others.
    enum Stream { JETS, POLES, BANDS, WEATHER, PALETTE, STREAMS };
    Derivation(const GiantDescription &desc, std::array<Random *, STREAMS> rng, bool compat)
        : rng_(rng), compat_(compat)
    {
        for (const GiantParam &p : giant_params())
            d_[p.key] = {p.value, p.integer_default};
        for (const auto &[k, v] : desc.values) {
            if (!d_.count(k))
                throw std::invalid_argument("unknown giant parameter " + k);
            d_[k] = {v, false};
        }
        seed_ = desc.seed;
        family_ = desc.family;
        air_ = desc.air;
    }

    GiantOptions run();

  private:
    double d(const char *k) const { return d_.at(k).v; }
    std::string s(const char *k) const { return d_.at(k).str(); }

    // Jets per hemisphere from the Rhines scale: rounded in new_planet.py's
    // way, a real number in native mode (a new jet grows in from the pole).
    double rhines_jets() const
    {
        double omega = 2 * M_PI / (d("rotation_h") * 3600);
        double r = d("radius_km") * 1000;
        double beta = 2 * omega * std::cos(45 * DEG) / r;
        double x = M_PI / 2 * r / (M_PI * std::sqrt(2 * d("jet_speed") / beta));
        if (compat_)
            x = std::nearbyint(x);
        return std::max(1.0, std::min(10.0, x));
    }

    // The eddy forcing: 0.05 x 10^t at and above 0.75 (Jupiter's default, as
    // new_planet.py had it), four times steeper below, so the low end reaches a
    // calm, zonal world: Saturn's 0.4 is 0.011, where 0.126 kept its jets
    // broken into swirls (OPAL and Cassini show ~25 laminar bands); the old
    // curve's whole range, 0.05 to 0.5, made eddies of about one strength.
    double solver_force(double t) const
    {
        if (compat_ || t >= 0.75)
            return 0.05 * std::pow(10.0, t);
        return 0.05 * std::pow(10.0, 0.75 + 4 * (t - 0.75));
    }

    double deformation() const
    {
        double omega = 2 * M_PI / (d("rotation_h") * 3600);
        double c = std::sqrt(R_GAS * d("temperature") / MEAN_MOLECULAR_WEIGHT);
        return std::min(0.2, std::max(0.02, DEFORM_FACTOR * c / (2 * omega * std::sin(45 * DEG)) /
                                                (d("radius_km") * 1000)));
    }

    // n jets, possibly fractional: jet k has strength min(1, n - k), and the
    // spacing makes a jet born at n = k sit at 88 degrees, beyond the profile.
    std::vector<Stop> hemisphere(double n, const std::vector<RGB> &base, std::optional<double> polar) const
    {
        double w = d("equator_width"), u = d("jet_speed");
        double step = (88 - w) / (n + 0.5);
        double jitter = d("jet_jitter"), retro = d("jet_retro");
        double pro = prograde();
        std::vector<Stop> stops = {{w * 1.0, pro > 0 ? -retro * u * 0.6 * pro : 0.0}};
        for (int k = 0; k < n; k++) {
            double decay = 1 - d("jet_decay") * k / std::max(n, 1.0);
            double a = (1 + jitter * base[std::size_t(k)][0]) * std::min(1.0, n - k);
            double lat_p = w + step * (k + 0.5) + jitter * step * 0.5 * base[std::size_t(k)][1];
            double lat_t = w + step * (k + 1.0) + jitter * step * 0.3 * base[std::size_t(k)][2];
            stops.push_back({lat_p, u * decay * a});
            stops.push_back({lat_t, -retro * u * decay * a});
        }
        if (polar) {
            std::vector<Stop> kept;
            for (const Stop &st : stops)
                if (st.first < *polar - 7)
                    kept.push_back(st);
            kept.push_back({*polar, u * 0.8});
            kept.push_back({*polar + 6, 0.0});
            stops = kept;
        }
        std::vector<Stop> out;
        for (const Stop &st : stops)
            if (st.first < 88)
                out.push_back(st);
        out.push_back({90.0, 0.0});
        return out;
    }

    std::string palette(const Palette &fam, const std::vector<double> &band);
    std::string storm_colour(const Palette &fam) const;

    RGB adjust(const RGB &c) const
    {
        RGB hsv = rgb_to_hsv(c);
        double sat = std::min(1.0, hsv[1] * d("saturation"));
        RGB out = hsv_to_rgb(py_mod(hsv[0] + d("hue") / 360, 1), sat, hsv[2]);
        if (!compat_) {
            // the haze's colour, as its filter; the veil layer does its blur
            double e = (d("haze") - 0.2) / 0.25;
            for (std::size_t i = 0; i < 3; i++)
                out[i] = std::min(1.0, out[i] * std::pow(haze_filter_[i], e));
            out = skew(out);
        }
        return out;
    }
    // The style keys past hue and saturation, on lightness alone (each colour
    // scaled as a whole, so hue and saturation stay the other keys'): gamma
    // bends it (above 1 darker mid-tones), contrast spreads it about the
    // zone-belt middle (above 1 bolder). 1, 1: the physical colours.
    RGB skew(RGB c) const
    {
        double g = d("palette_gamma"), k = d("palette_contrast");
        if (g == 1 && k == 1)
            return c;
        double l = std::max(0.3 * c[0] + 0.59 * c[1] + 0.11 * c[2], 1e-6), t = l;
        if (g != 1)
            t = std::pow(t, g);
        if (k != 1)
            t = std::max(0.0, pivot_ + (t - pivot_) * k);
        for (double &x : c)
            x = std::clamp(x * t / l, 0.0, 1.0);
        return c;
    }
    double pivot_ = 0.5;   // the skew's pivot: the mid colour's lightness, after gamma
    RGB haze_filter_ = {1, 1, 1};

    std::map<std::string, Value> d_;
    std::array<Random *, STREAMS> rng_;
    bool compat_;

    // How prograde the equatorial wind is: new_planet.py switches at 0; in
    // native mode it blends over |equator| < EQUATOR_BAND.
    double prograde() const
    {
        double e = d("equator");
        if (compat_)
            return e > 0 ? 1.0 : 0.0;
        double t = std::clamp(e / EQUATOR_BAND * 0.5 + 0.5, 0.0, 1.0);
        return t * t * (3 - 2 * t);
    }
    Random &rng(Stream s) const { return *rng_[std::size_t(s)]; }
    uint32_t seed_;
    std::string family_;
    SpectrumAir air_;
    std::vector<int> lats_;
    std::optional<double> pole_[2];   // north, south: a polygon pole's jet latitude
};

std::string Derivation::palette(const Palette &fam, const std::vector<double> &band)
{
    RGB zone = adjust(fam.zone), belt = adjust(fam.belt), polar = adjust(fam.pole);
    RGB mid = mix(zone, belt, 0.5);
    RGB veil = mix(mix(zone, {1, 1, 1}, 0.3), mid, 0.4);
    std::string out;
    std::size_t n = std::min(lats_.size(), band.size());
    for (std::size_t i = 0; i < n; i++) {
        int la = lats_[i];
        double b = band[i];
        RGB c = mix(mid, b > 0 ? zone : belt, std::abs(b) * d("band_contrast"));
        // The polar haze: new_planet.py's (lat/90)^4 hardly began before 60
        // degrees; Jupiter's polar stratospheric haze greys its disc from
        // about 45 (Cassini, Juno), Saturn's from about 60 to its dark cap.
        // Native mode ramps from 45 to 80.
        double pw = compat_ ? std::pow(std::abs(la) / 90.0, 4.0) : [&] {
            double t = std::clamp((std::abs(la) - 45.0) / 35.0, 0.0, 1.0);
            return t * t * (3 - 2 * t);
        }();
        c = mix(c, polar, d("polar_dark") * pw);
        const std::optional<double> &edge = pole_[la > 0 ? 0 : 1];
        if (edge && std::abs(la) > *edge)
            c = mix(c, polar, 0.8);
        // The haze: new_planet.py veiled the palette here and the flow's veil
        // layer veils it again; native mode leaves it to the layer, the
        // physical one, so a hazy world's bands are not washed out twice.
        if (compat_)
            c = mix(c, veil, d("haze") * 0.8);
        double vary[3];
        for (double &x : vary)
            x = rng(PALETTE).uniform(-1, 1);
        // new_planet.py varied each colour alone, which striped a methane world lilac and cyan. A little
        // more or less cloud is lighter or darker, and a shade nearer the gas's own colour.
        if (!compat_)
            vary[2] = 0.7 * vary[1], vary[0] = 1.15 * vary[1];
        for (int k = 0; k < 3; k++)
            c[std::size_t(k)] = std::min(1.0, c[std::size_t(k)] * (1 + 0.04 * vary[k]));
        if (!out.empty())
            out += ",";
        out += std::to_string(la) + ":" + hex(c);
    }
    return out;
}

std::string Derivation::storm_colour(const Palette &fam) const
{
    RGB zone = adjust(fam.zone), belt = adjust(fam.belt);
    double t = d("storm_tone");
    RGB c;
    if (t < 0) {
        RGB hsv = rgb_to_hsv(belt);
        c = hsv_to_rgb(hsv[0], std::min(1.0, hsv[1] * (1 - 0.5 * t)), hsv[2] * (1 + 0.45 * t));
    } else {
        c = mix(zone, {1, 1, 1}, 0.5 * t);
    }
    c = mix(c, adjust(fam.storm), d("storm_chroma") * (0.4 + 0.6 * d("band_contrast")));
    return hex(c);
}

GiantOptions Derivation::run()
{
    Palette fam_palette;
    const SpectrumWorld sw{d("temperature"), d("gravity"), d("radius_km"), d("haze"), air_};
    auto native_pal = [&](const Family &f) { return physical_palette(f, sw); };
    if (family_.empty() && !compat_) {
        fam_palette = blended_palette(d("temperature"), native_pal);
    } else {
        const Family *found = nullptr;
        for (const Family &f : FAMILIES)
            if (family_.empty() ? d("temperature") < f.top : family_ == f.name) {
                found = &f;
                break;
            }
        if (!found)
            throw std::invalid_argument("unknown cloud family " + family_);
        fam_palette = compat_ ? family_palette(*found) : native_pal(*found);
    }
    const Palette *fam = &fam_palette;
    haze_filter_ = fam_palette.haze;
    if (!compat_) {   // contrast's pivot: the middle of zone and belt, gamma applied
        RGB m = mix(fam_palette.zone, fam_palette.belt, 0.5);
        pivot_ = std::pow(0.3 * m[0] + 0.59 * m[1] + 0.11 * m[2], d("palette_gamma"));
    }

    // winds()
    double n = int(d("jets")) ? int(d("jets")) : rhines_jets();
    // Native mode draws rows for the most jets there can be, so the count
    // changes no other draw.
    std::vector<RGB> shared(static_cast<std::size_t>(compat_ ? n : 10));
    for (RGB &row : shared)
        for (double &x : row)
            x = rng(JETS).uniform(-1, 1);
    auto draw = [&]() {
        std::vector<RGB> rows = shared;
        double asym = d("asymmetry");
        for (RGB &row : rows)
            for (double &x : row)
                x = (1 - asym) * x + asym * rng(JETS).uniform(-1, 1);
        return rows;
    };
    const char *pole_keys[2] = {"polar_north", "polar_south"};
    for (int h = 0; h < 2; h++)
        if (d(pole_keys[h]) == 1)
            pole_[h] = rng(POLES).uniform(68, 80);
    std::vector<Stop> north = hemisphere(n, draw(), pole_[0]);
    std::vector<Stop> south = hemisphere(n, draw(), pole_[1]);
    std::vector<Stop> stops;
    for (auto it = south.rbegin(); it != south.rend(); ++it)
        stops.push_back({-it->first, it->second});
    stops.push_back({0.0, d("equator") * d("jet_speed")});
    stops.insert(stops.end(), north.begin(), north.end());
    std::vector<double> u;
    for (int la = -90; la <= 90; la++) {
        lats_.push_back(la);
        for (std::size_t i = 0; i + 1 < stops.size(); i++) {
            auto [lo, ulo] = stops[i];
            auto [hi, uhi] = stops[i + 1];
            if (lo <= la && la <= hi) {
                double t = (1 - std::cos(M_PI * (la - lo) / std::max(hi - lo, 1e-6))) / 2;
                u.push_back(ulo * (1 - t) + uhi * t);
                break;
            }
        }
    }
    u = smooth(u, 2);

    // bands()
    std::vector<double> a(u.size(), 0.0);
    for (std::size_t i = 1; i + 1 < u.size(); i++)
        a[i] = std::tanh(lats_[i] / 6.0) * (u[i + 1] - u[i - 1]) / 2;
    a = smooth(a, 3);
    double peak = 0;
    for (double x : a)
        peak = std::max(peak, std::abs(x));
    if (peak == 0)
        peak = 1;
    std::vector<double> z, band;
    for (double x : a)
        z.push_back(std::tanh(2.5 * x / peak));
    double strength = rng(BANDS).uniform(0.6, 1.3);
    // new_planet.py draws each band's strength as the band starts, so a band
    // appearing shifts every later draw. Native mode reads it from a smooth
    // random field of latitude at the band's edge: a fixed number of draws.
    std::array<double, 19> knots{};
    if (!compat_)
        for (double &k : knots)
            k = rng(BANDS).uniform(-1, 1);
    auto field = [&](double la) {
        double x = std::clamp((la + 90) / 10, 0.0, 18.0);
        int k = std::min(int(x), 17);
        double t = (1 - std::cos(M_PI * (x - k))) / 2;
        return knots[std::size_t(k)] * (1 - t) + knots[std::size_t(k + 1)] * t;
    };
    for (std::size_t i = 0; i < z.size(); i++) {
        if (i && (z[i] > 0) != (z[i - 1] > 0))
            strength = 1 + d("band_variety") *
                               (compat_ ? rng(BANDS).uniform(-1, 1) : field(lats_[std::min(i, lats_.size() - 1)]));
        band.push_back(z[i] * strength);
    }
    double w = d("equator_width");
    // A prograde equator is a bright zone, a retrograde one dimmer.
    double bright;
    if (compat_) {
        bright = d("equator") > 0 ? rng(BANDS).uniform(0.3, 1) : rng(BANDS).uniform(-0.2, 0.5);
    } else {
        double pro = prograde(), u01 = rng(BANDS).uniform(0, 1);
        bright = pro * (0.3 + 0.7 * u01) + (1 - pro) * (-0.2 + 0.7 * u01);
    }
    band.resize(std::min(band.size(), lats_.size()));
    // Native mode: within the equatorial jet's core the zone is the jet's own
    // (upwelling) brightness, not the shear's sign: a broad prograde jet's
    // flanks are cyclonic all the way out, and adding the two left Saturn's
    // equator, bright yellow in OPAL and Cassini, a belt from 5 to 20 degrees.
    for (std::size_t i = 0; i < band.size(); i++) {
        double e = std::exp(-std::pow(lats_[i] / w, 2.0));
        band[i] = std::max(-1.0, std::min(1.0, compat_ ? band[i] + bright * e : band[i] * (1 - e) + bright * e));
    }
    for (std::size_t i = 0; i < band.size(); i++) {
        int la = lats_[i];
        double style = la > 0 ? d("polar_north") : d("polar_south");
        if (style == 3)
            band[i] *= 1 - std::min(1.0, std::max(0.0, (std::abs(la) - 55) / 15.0));
    }
    band = smooth(band, 2);

    double step = (88 - w) / (n + 0.5) * DEG;
    double radius = py_round(std::min({d("storm_scale") * 2.5 * deformation(), 0.5 * step, d("storm_max")}), 4);

    // weather()
    std::vector<double> peaks;
    for (std::size_t i = 0; i + 1 < stops.size(); i++)
        if (stops[i].second > 0 && std::abs(stops[i].first) < 62 && stops[i].first != 0)
            peaks.push_back(stops[i].first);
    std::vector<std::array<double, 6>> trains;
    for (int i = 0; i < int(d("wave_trains")); i++) {
        if (d("wave_number") != 0) {
            std::array<double, 6> t;
            t[0] = i == 0 ? 0.0 : py_round(rng(WEATHER).uniform(-30, 30), 1);
            t[1] = double(int(d("wave_number")));
            t[2] = py_round(rng(WEATHER).uniform(0.3, 0.6), 3);
            t[3] = py_round(rng(WEATHER).uniform(25, 40), 1);
            t[4] = py_round(rng(WEATHER).uniform(20, 35), 1);
            t[5] = 0.5;
            trains.push_back(t);
        } else if (!peaks.empty()) {
            std::array<double, 6> t;
            t[0] = rng(WEATHER).choice(peaks);
            t[1] = double(rng(WEATHER).randint(8, 24));
            t[2] = py_round(rng(WEATHER).uniform(0.15, 0.4), 3);
            double on = double(rng(WEATHER).choice(std::vector<int>{0, 1}));
            t[3] = py_round(on * rng(WEATHER).uniform(10, 35), 1);
            t[4] = py_round(rng(WEATHER).uniform(4, 9), 1);
            t[5] = 0.5;
            trains.push_back(t);
        }
    }
    std::vector<std::pair<std::string, std::string>> extra;
    if (int(d("outbreaks")) && !peaks.empty()) {
        std::string v;
        for (int i = 0; i < int(d("outbreaks")); i++) {
            double lat = rng(WEATHER).choice(peaks);
            double size = rng(WEATHER).uniform(0.03, 0.07);
            double drift = rng(WEATHER).uniform(0.2, 0.6);
            v += (i ? "," : "") + fmt("%.1f", lat) + ":" + fmt("%.3f", size) + ":" + fmt("%.2f", drift);
        }
        extra.push_back({"outbreaks", v});
    }
    if (int(d("dark_spots"))) {
        std::string v;
        for (int i = 0; i < int(d("dark_spots")); i++) {
            double sgn = double(rng(WEATHER).choice(std::vector<int>{-1, 1}));
            double lat = sgn * rng(WEATHER).uniform(15, 45);
            double life = rng(WEATHER).uniform(30, 90);
            v += (i ? "," : "") + fmt("%.1f", lat) + ":" + fmt("%.3f", std::min(radius, 0.12)) + ":" +
                 fmt("%.0f", life);
        }
        extra.push_back({"dark-spots", v});
    }

    // polar_options()
    std::vector<std::string> rings;
    for (int h = 0; h < 2; h++) {
        double sgn = h == 0 ? 1 : -1;
        if (d(pole_keys[h]) == 1) {
            double lat = sgn * *pole_[h];
            double m = double(rng(WEATHER).randint(5, 8));
            trains.push_back({lat, m, 0.7, 0, 4, 0});
        } else if (d(pole_keys[h]) == 2) {
            double lat = rng(WEATHER).uniform(78, 84);
            long k = rng(WEATHER).randint(4, 8);
            double size = 0.3 * 2 * M_PI * std::cos(lat * DEG) / double(k);
            rings.push_back(std::to_string(int(sgn)) + ":" + std::to_string(k) + ":" + fmt("%.1f", lat) + ":" +
                            fmt("%.3f", size));
        }
    }

    // new_planet.py draws the palette's noise last, as it builds the options.
    std::string pal = palette(*fam, band);
    double haze = d("haze"), act = d("activity"), turb = d("turbulence");
    double spread = 0.012 * std::pow(10.0, d("detail")) * (1 - 0.5 * haze);
    std::string jets;
    for (const Stop &st : stops)
        jets += (jets.empty() ? "" : ",") + fmt("%.1f", st.first) + ":" + fmt("%.0f", st.second);
    auto both = [&](const char *kn, const char *ks) {
        return std::to_string(int(d(kn) == 3)) + ":" + std::to_string(int(d(ks) == 3));
    };
    std::vector<std::pair<std::string, std::string>> conf = {
        {"seed", std::to_string(seed_)},
        {"radius-km", s("radius_km")},
        {"rotation-h", s("rotation_h")},
        {"gravity", s("gravity")},
        {"solver-deform", py_repr(py_round(deformation(), 4))},
        {"solver-force", py_repr(py_round(solver_force(turb), 4))},
        {"jets", jets},
        {"palette", pal},
        {"band-spread", py_repr(py_round(spread, 4))},
        {"colour-noise", s("patchiness")},
        {"segregate", s("clumping")},
        {"intermittency", s("intermittency")},
        {"vortex-tail", s("oval_tail")},
        {"eddy-tail", s("eddy_tail")},
        {"eddy-size", s("eddy_size")},
        {"vortices", std::to_string(int(d("vortices")))},
        {"oval-mix", s("oval_white")},
        {"storms", std::to_string(int(d("storms")))},
        {"storm-colour", storm_colour(*fam)},
        // Plumes rise under the haze, which hides them as it does the bands.
        {"events", py_repr(py_round(2 * std::pow(8.0, act) * (compat_ ? 1.0 : 1 - 0.9 * std::clamp(haze - 0.1, 0.0, 1.0)), 3))},
        {"event-rate", py_repr(py_round(0.05 + 0.25 * act, 3))},
        {"event-bright", s("plume_bright")},
        {"blur", py_repr(py_round(1.0 + 0.4 * haze, 2))},
        {"recover", compat_ ? s("ink_fade") : py_repr(py_round(0.45 * d("ink_fade"), 2))},
        {"storm-size", py_repr(radius)},
        {"storm-size-spread", s("storm_spread")},
        {"storm-aspect", s("storm_aspect")},
        {"storm-colour-spread", s("storm_tint")},
        {"storm-spiral", compat_ ? s("storm_spiral") : py_repr(py_round(std::min(0.65, d("storm_spiral") * 1.4), 3))},
        {"oval-size", s("oval_size")},
        {"polar-calm", both("polar_north", "polar_south")},
    };
    conf.insert(conf.end(), extra.begin(), extra.end());
    // How soon stirred cloud is its band's again: where air rises it is remade
    // white, where it sinks it clears, as fast as eddies can mix the two. Set
    // so that as much of Jupiter's variation goes by latitude as on Cassini's
    // and Hubble's maps, 0.77 (at new_planet.py's 60, 0.65, and a slower
    // world's wide eddies had wiped its belts away).
    if (!compat_)
        conf.push_back({"relax", "1.5"});
    if (haze > 0.02) {
        double veil = std::min({1.2 * haze, 0.75, 0.0375 / d("haze_scale")});
        conf.push_back({"veil", fmt("%.3f", veil) + ":" + fmt("%.4f", d("haze_scale"))});
    }
    if (d("day_night") > 0) {
        // The hottest place lies east of noon, less so the faster the gas cools
        // (the hotter it is); degrees, ours.
        const double cools = std::clamp((d("temperature") - 700) / 1300, 0.0, 1.0);
        conf.push_back({"day-night", fmt("%.3f", d("day_night")) + ":" + fmt("%.1f", (40 - 28 * cools) * (1 - 0.6 * air_.vapour))});   // thick steam takes its light high up, and cools fast
        if (!compat_ && air_.vapour > 0 && fam->name == std::string("water"))
            conf.push_back({"day-colours", hex(fam->clear) + ":" + hex(fam->zone) + ":" + fmt("%.3f", air_.vapour)});
    }
    if (d("storm_life") > 0)
        conf.push_back({"storm-life", s("storm_life")});
    if (!compat_) {
        conf.push_back({"softness", "0.95"});
        conf.push_back({"storm-stir", "1"});
    }
    if (!trains.empty()) {
        std::string v;
        for (const auto &t : trains) {
            if (!v.empty())
                v += ",";
            for (std::size_t i = 0; i < 6; i++)
                v += (i ? ":" : "") + fmt("%g", t[i]);
        }
        conf.push_back({"wave-trains", v});
    }
    if (!rings.empty()) {
        std::string v;
        for (const std::string &r : rings)
            v += (v.empty() ? "" : ",") + r;
        conf.push_back({"polar-rings", v});
    }

    GiantOptions out;
    out.family = fam->name;
    out.options = "--solver";
    for (const auto &[k, v] : conf)
        out.options += " --" + k + " " + v;
    out.jets = int(std::ceil(n - 1e-9));
    out.deformation = deformation();
    // new_planet.py's NAME.lab
    out.look.bond = compat_ ? std::min(0.72, fam->bond * (1 + 0.4 * haze))
                            : std::min(fam->bond_cap, fam->bond * (1 + fam->haze_bright * haze));
    if (!compat_ && air_.vapour > 0 && fam->name == std::string("water"))   // steam's day side is half the world, less its evening
        out.look.bond += 0.4 * d("day_night") * air_.vapour * (fam->clear_bright - out.look.bond);
    out.look.veiled = fam->veiled;
    out.look.y_wave = d("y_wave");
    out.look.cirrus = d("cirrus") > 0.02 ? 4 - 2 * d("cirrus") : 0.0;
    if (!compat_)   // methane freezes to cloud where the tops are colder than ~90 K
        out.look.streaks = d("cirrus") * d("cirrus") * std::clamp((95 - d("temperature")) / 20, 0.0, 1.0), out.look.seed = seed_;
    return out;
}

std::vector<std::string> split(const std::string &s, char c)
{
    std::vector<std::string> out;
    std::istringstream in(s);
    std::string item;
    while (std::getline(in, item, c))
        out.push_back(item);
    return out;
}

std::vector<std::vector<float>> tuples(const std::string &s, std::size_t n)
{
    std::vector<std::vector<float>> out;
    for (const std::string &item : split(s, ',')) {
        out.emplace_back();
        for (const std::string &v : split(item, ':'))
            out.back().push_back(std::stof(v));
        if (out.back().size() != n)
            throw std::invalid_argument("expected " + std::to_string(n) + " numbers: " + item);
    }
    return out;
}

void parse_hex(const std::string &h, float rgb[3])
{
    if (h.size() != 6)
        throw std::invalid_argument("expected a colour RRGGBB: " + h);
    for (int k = 0; k < 3; ++k)
        rgb[k] = float(std::stoi(h.substr(std::size_t(k) * 2, 2), nullptr, 16)) / 255.0f;
}

}   // namespace

GiantOptions derive_giant(const GiantDescription &d, GiantRandom random)
{
    if (random == GiantRandom::Python) {
        PythonRandom rng(d.seed);
        return Derivation(d, {&rng, &rng, &rng, &rng, &rng}, true).run();
    }
    NativeRandom jets(d.seed), poles(d.seed + 0x9e3779b9U), bands(d.seed + 0x3c6ef372U),
        weather(d.seed + 0xdaa66d2bU), palette(d.seed + 0x78dde6e4U);
    return Derivation(d, {&jets, &poles, &bands, &weather, &palette}, false).run();
}

void apply_options(const std::string &options, SimParams &p)
{
    std::istringstream in(options);
    std::vector<std::string> args;
    for (std::string w; in >> w;)
        args.push_back(w);
    FlowParams &f = p.flow;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string a = args[i];
        auto next = [&]() -> const char * {
            if (i + 1 >= args.size())
                throw std::invalid_argument("missing value for " + a);
            return args[++i].c_str();
        };
        auto num = [&]() { return float(std::atof(next())); };
        if (a == "--solver") p.solver = true;
        else if (a == "--res") p.faceRes = std::atoi(next());
        else if (a == "--ss") p.supersample = std::atoi(next());
        else if (a == "--particles") p.particles = std::atoi(next());
        else if (a == "--seed") f.seed = uint32_t(std::strtoul(next(), nullptr, 10));
        else if (a == "--radius-km") p.radiusKm = num();
        else if (a == "--rotation-h") p.rotationHours = num();
        else if (a == "--gravity") p.gravity = num();
        else if (a == "--solver-deform") p.solverParams.deformRadius = num();
        else if (a == "--solver-force") p.solverParams.force = num();
        else if (a == "--jets") {
            f.jetStops.clear();
            for (const std::string &s : split(next(), ',')) {
                auto c = s.find(':');
                f.jetStops.push_back({std::stof(s.substr(0, c)), std::stof(s.substr(c + 1))});
            }
        } else if (a == "--palette") {
            f.paletteStops.clear();
            for (const std::string &s : split(next(), ',')) {
                auto c = s.find(':');
                float c3[3];
                parse_hex(s.substr(c + 1), c3);
                f.paletteStops.push_back({std::stof(s.substr(0, c)), c3[0], c3[1], c3[2]});
            }
        }
        else if (a == "--band-spread") f.bandSpread = num();
        else if (a == "--colour-noise") p.colourNoise = num();
        else if (a == "--segregate") p.segregate = num();
        else if (a == "--intermittency") f.intermittency = num();
        else if (a == "--vortex-tail") f.vortexSizeTail = num();
        else if (a == "--eddy-tail") f.eddySizeTail = num();
        else if (a == "--eddy-size") f.eddySize = num();
        else if (a == "--vortices") f.smallVortices = std::atoi(next());
        else if (a == "--oval-mix") f.ovalMix = num();
        else if (a == "--storms") f.storms = std::atoi(next());
        else if (a == "--storm-colour") { parse_hex(next(), f.stormColour); f.stormColourSet = true; }
        else if (a == "--events") p.eventAmp = num();
        else if (a == "--event-rate") p.eventRate = num();
        else if (a == "--event-bright") p.eventBright = num();
        else if (a == "--blur") p.blur = num();
        else if (a == "--softness") p.softness = num();
        else if (a == "--relax") p.relaxTime = num();
        else if (a == "--recover") p.recoverTime = num();
        else if (a == "--storm-size") f.stormSize = num();
        else if (a == "--storm-size-spread") f.stormSizeSpread = num();
        else if (a == "--storm-aspect") f.stormAspect = num();
        else if (a == "--storm-colour-spread") f.stormColourSpread = num();
        else if (a == "--storm-spiral") f.stormSpiral = num();
        else if (a == "--oval-size") f.ovalSize = num();
        else if (a == "--storm-stir") f.stormStir = std::atoi(next()) != 0;
        else if (a == "--storm-life") f.stormLife = num();
        else if (a == "--polar-calm") {
            auto v = tuples(next(), 2);
            f.polarCalm[0] = v[0][0];
            f.polarCalm[1] = v[0][1];
        } else if (a == "--wave-trains") {
            for (const auto &t : tuples(next(), 6))
                f.waveTrains.push_back({t[0], t[1], t[2], t[3], t[4], t[5]});
        } else if (a == "--outbreaks") {
            for (const auto &t : tuples(next(), 3))
                f.outbreaks.push_back({t[0], t[1], t[2]});
        } else if (a == "--dark-spots") {
            for (const auto &t : tuples(next(), 3))
                f.darkSpots.push_back({t[0], t[1], t[2]});
        } else if (a == "--polar-rings") {
            for (const auto &t : tuples(next(), 4))
                f.polarRings.push_back({t[0], int(t[1]), t[2], t[3]});
        } else if (a == "--day-night") {
            auto v = tuples(next(), 2);
            p.dayNight = p.solverParams.dayNight = v[0][0];
            p.hotEastDeg = v[0][1];
        } else if (a == "--day-colours") {
            const std::string s = next();
            parse_hex(s.substr(0, 6), p.dayColour), parse_hex(s.substr(7, 6), p.nightColour);
            p.dayColour[3] = p.nightColour[3] = std::stof(s.substr(14));
        } else if (a == "--veil") {
            auto v = tuples(next(), 2);
            p.veil = v[0][0];
            p.veilScale = v[0][1];
        } else {
            throw std::invalid_argument("unknown option " + a);
        }
    }
}

}   // namespace ecumene::flow
