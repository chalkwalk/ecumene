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
        uranus{76, 8.87, 25559, 0.5}, neptune{72, 11.15, 24764, 0.2};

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
                 {"neptune", "methane", neptune, {0.267, 0.471, 0.591}}};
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

    // every family, temperatures across its range: finite, in [0, 1], and smooth
    const char *families[] = {"methane", "ammonia", "water", "clear"};
    for (const char *f : families) {
        SpectrumColours prev{};
        bool first = true;
        for (double t = 50; t <= 1000; t *= 1.02) {
            SpectrumColours c = spectrum_colours({t, 15, 50000, 0.3}, f);
            for (std::size_t k = 0; k < 3; k++) {
                check(std::isfinite(c.zone[k]) && c.zone[k] >= 0 && c.zone[k] <= 1, std::string(f) + " finite");
                if (!first)
                    check(std::abs(c.zone[k] - prev.zone[k]) < 0.05, std::string(f) + " smooth in temperature");
            }
            prev = c, first = false;
        }
    }
    check(!spectrum_family("sulfuric") && spectrum_family("ammonia"), "which families have a model");
    std::printf(failures ? "%d failures\n" : "ok\n", failures);
    return failures ? 1 : 0;
}
