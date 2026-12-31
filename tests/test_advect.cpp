// Particles, lifted from fluid_advect, checked against fluid_advect itself:
// tests/data/advect_reference.bin was written by tools/advect_reference.cpp
// with fluid_advect's own Planet and advect.comp, for the configurations in
// tests/advect_configs.inc.
//  - Seeding is CPU code: bit for bit.
//  - Stepping is GPU code from another compiler: it must agree as closely as
//    fluid_advect agrees with itself on two drivers (bounds below). On this
//    machine's RADV it agrees bit for bit.
//  - The flow model after the run (where vortices sit, moved by velocities
//    read back from the GPU in config 2) must agree to float precision.
// Skipped (77) with no GPU.

#include <cmath>
#include <cstring>
#include <fstream>
#include <vector>

#include "check.hpp"
#include "core/gpu.hpp"
#include "flow/sim.hpp"
#include "advect_configs.inc"

using namespace ecumene;
using namespace ecumene::flow;

namespace {

constexpr int FLOATS = ADVECT_PARTICLES * 12;

struct Compare {
    double position = 0;   // worst angular distance, in particle spacings
    double value = 0;      // worst difference in colour, height, anomaly, cloud
    double life = 0;
    double shape = 0;      // worst relative difference in the cell's shape tensor
    double identical = 0;  // fraction of particles bit for bit the same
    int outliers = 0;      // particles whose values differ by more than 1e-4
    int shape_outliers = 0;   // particles whose shape tensor differs by more than 0.1
};

float half_to_float(uint16_t h)
{
    const uint32_t sign = uint32_t(h >> 15) << 31, exp = (h >> 10) & 31u, man = h & 1023u;
    uint32_t bits;
    if (exp == 0)
        return (h >> 15 ? -1.0f : 1.0f) * std::ldexp(float(man), -24);
    if (exp == 31)
        bits = sign | 0x7F800000u | (man << 13);
    else
        bits = sign | ((exp + 112u) << 23) | (man << 13);
    float f;
    std::memcpy(&f, &bits, 4);
    return f;
}

Compare compare(const float *got, const float *want)
{
    Compare c;
    const double r0 = std::sqrt(4 * 3.14159265358979 / ADVECT_PARTICLES);
    int same = 0;
    for (int i = 0; i < ADVECT_PARTICLES; ++i) {
        const float *g = got + i * 12, *w = want + i * 12;
        if (std::memcmp(g, w, 48) == 0)
            ++same;
        const double dot = double(g[0]) * w[0] + double(g[1]) * w[1] + double(g[2]) * w[2];
        const double cx = double(g[1]) * w[2] - double(g[2]) * w[1], cy = double(g[2]) * w[0] - double(g[0]) * w[2],
                     cz = double(g[0]) * w[1] - double(g[1]) * w[0];
        c.position = std::max(c.position, std::atan2(std::sqrt(cx * cx + cy * cy + cz * cz), dot) / r0);
        for (int k = 4; k < 12; ++k)
            if (k != 8)
                c.value = std::max(c.value, double(std::fabs(g[k] - w[k])));
        c.life = std::max(c.life, double(std::fabs(g[8] - w[8])));
        // The cell's shape as the tensor R diag(s^2, 1/s^2) R^T, which does not
        // care which way round the axis points or where a round cell's axis is.
        uint32_t gb, wb;
        std::memcpy(&gb, &g[3], 4);
        std::memcpy(&wb, &w[3], 4);
        auto tensor = [](uint32_t bits, double t[3]) {
            const double th = half_to_float(uint16_t(bits)), st = half_to_float(uint16_t(bits >> 16));
            const double a = st * st, b = 1 / (st * st), cs = std::cos(th), sn = std::sin(th);
            t[0] = a * cs * cs + b * sn * sn;
            t[1] = (a - b) * cs * sn;
            t[2] = a * sn * sn + b * cs * cs;
        };
        double tg[3], tw[3], sd = 0;
        tensor(gb, tg);
        tensor(wb, tw);
        for (int k = 0; k < 3; ++k)
            sd = std::max(sd, std::fabs(tg[k] - tw[k]) / std::max(1.0, std::fabs(tw[k])));
        c.shape = std::max(c.shape, sd);
        if (sd > 0.1)
            ++c.shape_outliers;
        double v = 0;
        for (int k = 4; k < 12; ++k)
            if (k != 8)
                v = std::max(v, double(std::fabs(g[k] - w[k])));
        if (v > 1e-4)
            ++c.outliers;
    }
    c.identical = double(same) / ADVECT_PARTICLES;
    return c;
}

}   // namespace

int main(int argc, char **argv)
{
    if (argc != 2) {
        std::fprintf(stderr, "usage: test_advect REFERENCE.bin\n");
        return 2;
    }
    std::ifstream in(argv[1], std::ios::binary);
    int32_t h[4] = {};
    in.read(reinterpret_cast<char *>(h), sizeof h);
    CHECK(in && h[0] == ADVECT_CONFIGS && h[1] == ADVECT_PARTICLES && h[2] == ADVECT_CALLS &&
          h[3] == int32_t(sizeof(FlowUBO)));
    if (g_failures)
        return test_result("advect");

    std::unique_ptr<Device> dev;
    try {
        dev = Device::create_headless();
    } catch (const GpuError &e) {
        std::fprintf(stderr, "advect: no GPU (%s); skipped\n", e.what());
        return 77;
    }

    for (int c = 0; c < ADVECT_CONFIGS; ++c) {
        std::vector<float> want(FLOATS);
        SimParams sp;
        advect_config(sp, c);
        Sim sim(*dev, sp);

        in.read(reinterpret_cast<char *>(want.data()), FLOATS * 4);
        std::vector<float> got = sim.read_particles();
        CHECK(first_difference(got.data(), want.data(), FLOATS * 4) < 0);   // seeding: CPU, but for rounding

        for (int k = 0; k < ADVECT_CALLS; ++k) {
            sim.step(ADVECT_SUBSTEPS);
            in.read(reinterpret_cast<char *>(want.data()), FLOATS * 4);
            got = sim.read_particles();
            const Compare m = compare(got.data(), want.data());
            std::fprintf(stderr,
                         "config %d, step %d: %.1f%% identical; worst position %.2e spacings, value %.2e, "
                         "life %.2e, shape %.2e; %d values off by > 1e-4, %d shapes by > 0.1\n",
                         c, (k + 1) * ADVECT_SUBSTEPS, 100 * m.identical, m.position, m.value, m.life, m.shape,
                         m.outliers, m.shape_outliers);
            // Bounds: what fluid_advect itself shows between two OpenGL drivers
            // (radeonsi and llvmpipe) on these configurations: positions within
            // 5e-5 spacings; values within 2.2e-3, 14% of particles beyond 1e-4;
            // cells' shapes (half floats, repacked every step; early on the
            // cells are near round, so their axes are ill-defined) differing
            // by 0.026 in the median, 4% beyond 0.1, at worst 1.04.
            CHECK(m.position < 1e-3);
            CHECK(m.value < 5e-3);
            CHECK(m.life < 1e-5);
            CHECK(m.outliers < ADVECT_PARTICLES / (kLooseGpu ? 2 : 5));   // 42% on Metal, none by more than 1.6e-3
            CHECK(m.shape_outliers < ADVECT_PARTICLES / 10);
            CHECK(m.shape < 2.0);
        }

        FlowUBO want_ubo, got_ubo;
        std::memset(&got_ubo, 0, sizeof got_ubo);
        in.read(reinterpret_cast<char *>(&want_ubo), sizeof want_ubo);
        sim.flow().pack(got_ubo);
        // Vortex centres and frames: float precision (they moved with GPU velocities in config 2).
        double worst = 0;
        for (int v = 0; v < kMaxVortices; ++v)
            for (int a = 0; a < 4; ++a) {
                worst = std::max(worst, double(std::fabs(got_ubo.vort[v].c[a] - want_ubo.vort[v].c[a])));
                worst = std::max(worst, double(std::fabs(got_ubo.vort[v].e[a] - want_ubo.vort[v].e[a])));
            }
        std::fprintf(stderr, "config %d: flow model after the run: worst vortex difference %.2e%s\n", c, worst,
                     std::memcmp(&got_ubo, &want_ubo, sizeof got_ubo) == 0 ? " (bit for bit)" : "");
        CHECK(got_ubo.counts[0] == want_ubo.counts[0]);
        CHECK(worst < 1e-4);
    }
    CHECK(bool(in));
    return test_result("advect");
}
