// The analytic flow, lifted from fluid_advect, checked against fluid_advect
// itself: tests/data/flow_reference.bin was written by tools/flow_reference.cpp
// from fluid_advect's FlowModel and its OpenGL shader, for the configurations in
// tests/flow_configs.inc.
//  - The CPU side (tables, packed uniform block) must match but for rounding
//    (first_difference): the random numbers are the same on every system
//    (core/random.hpp), the last digit of a sine is not.
//  - The GPU side is a different compiler (glslc and Vulkan, not the GL
//    driver), so velocities must match to float precision, relative to the
//    flow's typical speed. (On this machine's RADV they match bit for bit.)
//    The reference changes two lines of fluid_advect's shader to what Ecumene
//    does, for reasons given in shaders/flow.glsl: latitude from atan, and the
//    belt eddies' cell index without % on negative numbers.
// The GPU part is skipped with no GPU (exit 77 only if nothing else ran).

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <fstream>
#include <vector>

#include "check.hpp"
#include "core/gpu.hpp"
#include "flow/flow_model.hpp"
#include "flow_configs.inc"

using namespace ecumene;
using namespace ecumene::flow;

namespace {

struct Reference {
    std::vector<float> jet, palette;
    FlowUBO ubo;
    std::vector<float> results;   // 8 floats per point
};

std::vector<Reference> load(const char *path)
{
    std::ifstream in(path, std::ios::binary);
    int32_t h[4] = {};
    in.read(reinterpret_cast<char *>(h), sizeof h);
    CHECK(in && h[0] == FLOW_CONFIGS && h[1] == kLutSize && h[2] == int32_t(sizeof(FlowUBO)) && h[3] == FLOW_POINTS);
    if (g_failures)
        return {};
    std::vector<Reference> refs(FLOW_CONFIGS);
    for (Reference &r : refs) {
        r.jet.resize(std::size_t(kLutSize) * 8);
        r.palette.resize(std::size_t(kLutSize) * 24);
        r.results.resize(std::size_t(FLOW_POINTS) * 8);
        in.read(reinterpret_cast<char *>(r.jet.data()), r.jet.size() * 4);
        in.read(reinterpret_cast<char *>(r.palette.data()), r.palette.size() * 4);
        in.read(reinterpret_cast<char *>(&r.ubo), sizeof r.ubo);
        in.read(reinterpret_cast<char *>(r.results.data()), r.results.size() * 4);
    }
    CHECK(bool(in));
    return refs;
}

// storms_are_stirred: with stormStir every great storm carries the life of the
// eddies inside it, one turn of its core at the rate its own flow turns there,
// and nothing else in the flow changes; without it, no storm does.
void storms_are_stirred()
{
    FlowParams p;
    p.storms = 3;
    FlowUBO off, on;
    FlowModel a, b;
    a.init(p);
    a.pack(off);
    p.stormStir = true;
    b.init(p);
    b.pack(on);
    int storms = 0;
    for (std::size_t i = 0; i < b.vortices().size(); ++i) {
        const VortexGPU &v = on.vort[i];
        CHECK(off.vort[i].e[3] == 0);
        const bool great = b.vortices()[i].kind == kStorm;
        CHECK((v.e[3] > 0) == great);
        if (!great)
            continue;
        storms++;
        const double rate = 2 * std::fabs(v.k[2]) * std::sqrt(double(v.k[0]) * v.k[1]);
        CHECK(std::fabs(v.e[3] * rate / (2 * M_PI) - 1) < 1e-3);
    }
    CHECK(storms == 3);
    for (std::size_t i = 0; i < b.vortices().size(); ++i)
        on.vort[i].e[3] = on.vort[i].n[3] = 0;
    CHECK(std::memcmp(&on, &off, sizeof on) == 0);
}

}   // namespace

// Our own distributions give what GCC's library gave when the references, and every world so far, were made.
void random_as_ever()
{
    std::mt19937 a(5), b(5);
    NormalFloat n;
    double u = 0, g = 0;
    for (int i = 0; i < 1000; ++i)
        u += double(UniformFloat{-1, 3}(a));
    for (int i = 0; i < 1000; ++i)
        g += double(n(b)) * i;
    CHECK_NEAR(u, 1017.748754620552, 1e-9);     // no maths library in these: exact everywhere
    CHECK_NEAR(g, -8429.285461, 1e-2);
#if defined(__GLIBCXX__) && __GNUC__ < 16
    std::mt19937 c(9), d(9);
    std::uniform_real_distribution<float> su(-1, 3);
    std::normal_distribution<float> sn(0, 1);
    NormalFloat on;
    int off = 0;
    for (int i = 0; i < 100000; ++i)
        off += su(c) != UniformFloat{-1, 3}(d);
    for (int i = 0; i < 100000; ++i)
        off += sn(c) != on(d);
    CHECK(off == 0);
#endif
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        std::fprintf(stderr, "usage: test_flow REFERENCE.bin\n");
        return 2;
    }
    storms_are_stirred();
    random_as_ever();
    std::vector<Reference> refs = load(argv[1]);
    if (refs.empty())
        return test_result("flow");

    std::unique_ptr<Device> dev;
    try {
        dev = Device::create_headless();
    } catch (const GpuError &e) {
        std::fprintf(stderr, "flow: no GPU (%s); GPU checks skipped\n", e.what());
    }

    std::vector<float> points(std::size_t(FLOW_POINTS) * 4, 0.0f);
    for (int i = 0; i < FLOW_POINTS; ++i)
        flow_point(i, &points[std::size_t(i) * 4]);

    for (int c = 0; c < FLOW_CONFIGS; ++c) {
        const Reference &ref = refs[std::size_t(c)];
        FlowParams p;
        flow_config(p, c);
        FlowModel m;
        m.init(p);
        for (int k = 0; k < FLOW_STEPS; ++k)
            m.advance(FLOW_DT);
        FlowUBO ubo;
        std::memset(&ubo, 0, sizeof ubo);
        m.pack(ubo);

        int d;
        // (the jets' largest value is about 90; Windows' worst difference 1.2e-4)
        CHECK((d = first_difference(m.jetTable().data(), ref.jet.data(), ref.jet.size() * 4, 3e-4f)) < 0);
        if (d >= 0) std::fprintf(stderr, "config %d: jet table differs at float %d\n", c, d);
        CHECK((d = first_difference(m.paletteTable().data(), ref.palette.data(), ref.palette.size() * 4)) < 0);
        if (d >= 0) std::fprintf(stderr, "config %d: palette differs at float %d\n", c, d);
        CHECK((d = first_difference(&ubo, &ref.ubo, sizeof ubo)) < 0);
        if (d >= 0) std::fprintf(stderr, "config %d: uniform block differs at word %d\n", c, d);
        if (!dev)
            continue;

        Cube solver(*dev, 1, Format::RGBA32F);
        Buffer jet(*dev, m.jetTable().size() * 4), pal(*dev, m.paletteTable().size() * 4);
        Buffer params(*dev, sizeof ubo), query(*dev, points.size() * 4), out(*dev, std::size_t(FLOW_POINTS) * 32);
        jet.upload(m.jetTable());
        pal.upload(m.paletteTable());
        params.upload(&ubo, sizeof ubo);
        query.upload(points);
        Kernel::Layout layout;
        layout.sampled = 1;
        layout.read_buffers = 4;
        layout.buffers = 1;
        layout.threads_x = 64;
        layout.threads_y = 1;
        Kernel k(*dev, "flow_eval", layout);
        Bindings b;
        b.sampled = {{&solver, Filter::Linear}};
        b.read_buffers = {&jet, &pal, &params, &query};
        b.buffers = {&out};
        k.run_items(b, FLOW_POINTS);
        std::vector<float> got = out.read<float>();
        if (const char *dump = std::getenv("FLOW_DUMP")) {   // FLOW_DUMP=PREFIX writes PREFIX0, PREFIX1, ... for study
            std::ofstream f(std::string(dump) + std::to_string(c), std::ios::binary);
            f.write(reinterpret_cast<const char *>(got.data()), std::streamsize(got.size() * 4));
        }

        // Errors relative to the RMS speed and RMS stream-function gradient.
        double speed2 = 0, grad2 = 0, verr = 0, gerr = 0, psierr = 0, psi2 = 0;
        for (int i = 0; i < FLOW_POINTS; ++i) {
            const float *g = &got[std::size_t(i) * 8], *r = &ref.results[std::size_t(i) * 8];
            for (int a = 0; a < 3; ++a) {
                grad2 += double(r[a]) * r[a];
                speed2 += double(r[4 + a]) * r[4 + a];
                gerr = std::max(gerr, std::fabs(double(g[a]) - r[a]));
                verr = std::max(verr, std::fabs(double(g[4 + a]) - r[4 + a]));
            }
            psi2 += double(r[3]) * r[3];
            psierr = std::max(psierr, std::fabs(double(g[3]) - r[3]));
        }
        const double vrms = std::sqrt(speed2 / FLOW_POINTS), grms = std::sqrt(grad2 / FLOW_POINTS),
                     prms = std::sqrt(psi2 / FLOW_POINTS);
        std::fprintf(stderr, "config %d: rms speed %.4g, worst velocity error %.3g (%.2e rel), gradient %.2e rel, psi %.2e rel\n",
                     c, vrms, verr, verr / vrms, gerr / grms, psierr / prms);
        CHECK(vrms > 0);
        CHECK(verr / vrms < 1e-4);
        CHECK(gerr / grms < (kLooseGpu ? 3e-4 : 1e-4));   // 1.8e-4 on Metal
        CHECK(psierr / prms < 1e-4);
    }
    return test_result("flow");
}
