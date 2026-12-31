// The spectrum model (src/flow/spectrum.hpp): the C++ agrees with its
// prototype (tools/spectra/model.py), each test world's disc has the colour
// its measured spectrum gives an eye (tools/spectra/eye.py, Karkoschka 1994),
// and every family gives finite colours that change smoothly with temperature.
#include <cmath>
#include <cstdio>
#include <string>

#include "flow/spectrum.hpp"

using namespace ecumene::flow;

static int failures = 0;
static void check(bool ok, const std::string &what)
{
    if (!ok) {
        std::printf("FAIL %s\n", what.c_str());
        failures++;
    }
}

int main()
{
    const SpectrumWorld jupiter{165, 24.79, 71492, 0.2}, saturn{135, 10.44, 60268, 0.45},
        uranus{76, 8.87, 25559, 0.5}, neptune{72, 11.15, 24764, 0.2}, titan{94, 1.35, 2575, 0.75},
        venus{230, 8.87, 6052, 0.4};

    // the prototype's numbers (model.py, the same constants)
    SpectrumColours j = spectrum_colours(jupiter, "ammonia"), n = spectrum_colours(neptune, "methane");
    const double jz[3] = {0.9507, 0.9497, 0.7969}, jb[3] = {0.5623, 0.3884, 0.1719}, nz[3] = {0.4121, 0.7033, 0.9421};
    for (std::size_t k = 0; k < 3; k++) {
        check(std::abs(j.zone[k] - jz[k]) < 2e-3, "jupiter zone matches model.py");
        check(std::abs(j.belt[k] - jb[k]) < 2e-3, "jupiter belt matches model.py");
        check(std::abs(n.zone[k] - nz[k]) < 2e-3, "neptune zone matches model.py");
    }

    // against the measured spectra: luminance within 10%, each channel's share within 12%
    struct Case {
        const char *name, *family;
        SpectrumWorld w;
        double eye[3];
    } cases[] = {{"jupiter", "ammonia", jupiter, {0.511, 0.506, 0.411}},
                 {"saturn", "ammonia", saturn, {0.542, 0.476, 0.318}},
                 {"uranus", "methane", uranus, {0.361, 0.551, 0.591}},
                 {"neptune", "methane", neptune, {0.267, 0.471, 0.591}},
                 {"titan", "hydrocarbon", titan, {0.279, 0.216, 0.118}}};
    for (const Case &c : cases) {
        auto d = spectrum_disc_rgb(c.w, c.family);
        auto lum = [](const double *x) { return 0.2126 * x[0] + 0.7152 * x[1] + 0.0722 * x[2]; };
        double ld = lum(d.data()), le = lum(c.eye);
        std::printf("%-8s disc %.3f %.3f %.3f  measured %.3f %.3f %.3f\n", c.name, d[0], d[1], d[2], c.eye[0],
                    c.eye[1], c.eye[2]);
        check(std::abs(ld / le - 1) < 0.10, std::string(c.name) + " brightness");
        for (std::size_t k = 0; k < 3; k++)
            check(std::abs((d[k] / ld) / (c.eye[k] / le) - 1) < 0.12, std::string(c.name) + " colour");
    }

    // Physical anchors for the remaining optical-property families (Venus, Class IV, Class V)
    auto lum = [](const std::array<double, 3> &x) { return 0.2126 * x[0] + 0.7152 * x[1] + 0.0722 * x[2]; };
    {
        // Clouds take the colour of the gas they are in: white in steam, blue-green under methane.
        SpectrumWorld steam{300, 9.8, 6371, 0.3}, methane = steam;   // hazy: white all the same
        steam.air = {0, 18, 0.42, 0, 0}, methane.air = {0, 16, 1.5, 1, 1};
        const auto s = spectrum_disc_rgb(steam, "water"), m = spectrum_disc_rgb(methane, "water");
        std::printf("%-8s disc %.3f %.3f %.3f  under methane %.3f %.3f %.3f\n", "steam", s[0], s[1], s[2], m[0], m[1], m[2]);
        check(std::abs(s[0] / s[1] - 1) < 0.06 && std::abs(s[2] / s[1] - 1) < 0.06, "steam's cloud white");
        check(m[0] < 0.9 * m[1], "cloud under methane blue-green");
        steam.haze = 0.08, steam.air.vapour = 1;   // steam_gaps_are_blue, under cloud that stays white
        const auto v = spectrum_colours(steam, "water");
        std::printf("%-8s clear %.3f %.3f %.3f\n", "steam", v.clear[0], v.clear[1], v.clear[2]);
        check(v.clear[2] > 1.5 * v.clear[1] && v.clear[1] > 2 * v.clear[0], "clear steam blue");
        check(v.zone[0] > 0.9 * v.zone[2] && v.belt[2] > 1.2 * v.belt[0], "steam's cloud white, its gaps blue");
    }
    auto vd = spectrum_disc_rgb(venus, "sulfuric");
    std::printf("%-8s disc %.3f %.3f %.3f  p_V %.3f\n", "venus", vd[0], vd[1], vd[2], lum(vd));
    check(lum(vd) > 0.55 && vd[0] > vd[2], "venus bright warm cream");
    auto ad = spectrum_disc_rgb({1100, 15, 70000, 0.2}, "alkali");
    std::printf("%-8s disc %.3f %.3f %.3f  p_V %.3f\n", "alkali", ad[0], ad[1], ad[2], lum(ad));
    check(lum(ad) < 0.08, "alkali Class IV dark");
    auto sd = spectrum_disc_rgb({1700, 15, 70000, 0.2}, "silicate");
    std::printf("%-8s disc %.3f %.3f %.3f  p_V %.3f\n", "silicate", sd[0], sd[1], sd[2], lum(sd));
    check(lum(sd) > 0.25 && sd[0] > sd[2], "silicate Class V bright warm mineral");

    // every family, temperatures across its range: finite, in [0, 1], and smooth
    {
        // water_belts_show_blue_gaps where sunlight makes no brown, and salts pale a clear giant's zones
        SpectrumWorld g{280, 20, 70000, 0.2, {}};
        // water_belts_are_stained as Jupiter's are, where it does: dimmer than the zones by at least half
        // as much as his, and browner, so that a cold giant has bands to see.
        for (double top : {210.0, 280.0}) {
            SpectrumWorld cold{top, 40, 71492, 0.15, {}}, jove{165, 24.79, 71492, 0.2, {}};
            const auto w = spectrum_colours(cold, "water"), j = spectrum_colours(jove, "ammonia");
            const double dim = 1 - lum(w.belt) / lum(w.zone), his = 1 - lum(j.belt) / lum(j.zone);
            std::printf("water %.0f K: belts %.2f dimmer than zones (Jupiter's %.2f)\n", top, dim, his);
            check(dim > 0.5 * his && dim < his, "a water giant's belts stained");
            check(w.belt[0] / w.belt[2] > 1.1 * w.zone[0] / w.zone[2], "and browner than its zones");
        }
        g.air.organic = 0;
        const auto c = spectrum_colours(g, "water");
        check(c.belt[0] < 0.8 * c.zone[0] && c.belt[2] / c.belt[0] > 1.1 * c.zone[2] / c.zone[0], "water belts show blue gaps");
        g.t1bar = 700, g.air.organic = 1;
        const auto s = spectrum_colours(g, "clear");
        g.gravity = 5, g.haze = 0.1;
        const auto t = spectrum_colours(g, "clear");
        check(t.zone[0] / t.zone[2] > 1.2 * t.belt[0] / t.belt[2] && s.zone[0] > s.belt[0], "salts pale a clear giant's zones");
    }
    const char *families[] = {"methane", "ammonia", "water", "clear", "alkali", "silicate", "sulfuric", "hydrocarbon"};
    for (const char *f : families) {
        SpectrumColours prev{};
        bool first = true;
        for (double t = 50; t <= 2000; t *= 1.02) {
            SpectrumColours c = spectrum_colours({t, 15, 50000, 0.3}, f);
            for (std::size_t k = 0; k < 3; k++) {
                check(std::isfinite(c.zone[k]) && c.zone[k] >= 0 && c.zone[k] <= 1, std::string(f) + " finite");
                if (!first)
                    check(std::abs(c.zone[k] - prev.zone[k]) < 0.05, std::string(f) + " smooth in temperature");
            }
            prev = c, first = false;
        }
    }
    check(spectrum_family("sulfuric") && spectrum_family("hydrocarbon") && !spectrum_family("bogus"),
          "which families have a model");
    std::printf(failures ? "%d failures\n" : "ok\n", failures);
    return failures ? 1 : 0;
}
