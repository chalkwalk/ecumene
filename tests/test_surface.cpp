// The Voronoi surface, lifted from fluid_advect, on Ecumene's equi-angular grid.
//  1. The jump flood finds each texel's nearest particle cell: checked against
//     brute force on the CPU over a sample of texels. Every texel is reached.
//  2. The surface matches fluid_advect's (tools/surface_reference.cpp): both
//     sampled at the same directions, each in its own grid. The grids differ,
//     so values differ near cell edges; the bounds say how much.
//  3. Particles that read the surface back (diffusion, respawning, the decks'
//     cloud) stay with fluid_advect's: positions as in tests/test_advect.cpp
//     (the flow does not depend on colour; bit for bit on RADV), values within
//     the bounds below.
// Skipped (77) with no GPU.

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <random>
#include <vector>

#include "check.hpp"
#include "core/cube.hpp"
#include "core/gpu.hpp"
#include "flow/sim.hpp"
#include "surface_configs.inc"

using namespace ecumene;
using namespace ecumene::flow;

namespace {

float half_to_float(uint16_t h)
{
    const uint32_t sign = uint32_t(h >> 15) << 31, exp = (h >> 10) & 31u, man = h & 1023u;
    if (exp == 0)
        return (h >> 15 ? -1.0f : 1.0f) * std::ldexp(float(man), -24);
    uint32_t bits = exp == 31 ? (sign | 0x7F800000u | (man << 13)) : (sign | ((exp + 112u) << 23) | (man << 13));
    float f;
    std::memcpy(&f, &bits, 4);
    return f;
}

// particles.glsl's cellDist2, in double.
double cell_dist2(const Vec3 &d, const float *pos, double inv_r02, bool aniso)
{
    const Vec3 p{pos[0], pos[1], pos[2]};
    const double c = d.x * p.x + d.y * p.y + d.z * p.z;
    if (c <= 0.05)
        return 1e30;
    const Vec3 delta{d.x / c - p.x, d.y / c - p.y, d.z / c - p.z};
    if (!aniso)
        return (delta.x * delta.x + delta.y * delta.y + delta.z * delta.z) * inv_r02;
    uint32_t bits;
    std::memcpy(&bits, &pos[3], 4);
    const double theta = half_to_float(uint16_t(bits)), s = half_to_float(uint16_t(bits >> 16));
    Vec3 e = std::fabs(p.y) < 0.9999 ? Vec3{p.z, 0, -p.x} : Vec3{1, 0, 0};
    const double ep = e.x * p.x + e.y * p.y + e.z * p.z;
    e = {e.x - ep * p.x, e.y - ep * p.y, e.z - ep * p.z};
    const double el = std::sqrt(e.x * e.x + e.y * e.y + e.z * e.z);
    e = {e.x / el, e.y / el, e.z / el};
    const Vec3 n{p.y * e.z - p.z * e.y, p.z * e.x - p.x * e.z, p.x * e.y - p.y * e.x};
    const Vec3 a{std::cos(theta) * e.x + std::sin(theta) * n.x, std::cos(theta) * e.y + std::sin(theta) * n.y,
                 std::cos(theta) * e.z + std::sin(theta) * n.z};
    const Vec3 b{p.y * a.z - p.z * a.y, p.z * a.x - p.x * a.z, p.x * a.y - p.y * a.x};
    const double pm = delta.x * a.x + delta.y * a.y + delta.z * a.z, pn = delta.x * b.x + delta.y * b.y + delta.z * b.z;
    return (pm * pm / (s * s) + pn * pn * s * s) * inv_r02;
}

void check_flood(const std::vector<uint32_t> &ids, const std::vector<float> &particles, int N, bool aniso)
{
    const int n = SURFACE_PARTICLES;
    const double inv_r02 = n / (4 * 3.14159265358979);
    int unreached = 0, sampled = 0, exact = 0, near_tie = 0;
    for (std::size_t t = 0; t < ids.size(); ++t)
        if (ids[t] == 0)
            ++unreached;
    for (std::size_t t = 0; t < ids.size(); t += 5) {
        const int f = int(t / (std::size_t(N) * N)), j = int(t / N % N), i = int(t % N);
        const Vec3 d = cube_texel_direction(f, i, j, N);
        double best = 1e300;
        int best_id = -1;
        for (int k = 0; k < n; ++k) {
            const double s = cell_dist2(d, &particles[std::size_t(k) * 12], inv_r02, aniso);
            if (s < best) {
                best = s;
                best_id = k;
            }
        }
        ++sampled;
        if (ids[t] == uint32_t(best_id + 1))
            ++exact;
        else if (ids[t] != 0 &&
                 cell_dist2(d, &particles[std::size_t(ids[t] - 1) * 12], inv_r02, aniso) < best * 1.05 + 0.01)
            ++near_tie;
    }
    std::fprintf(stderr, "  flood: %d unreached; of %d sampled texels %.2f%% exact, %.2f%% near ties, %.2f%% wrong\n",
                 unreached, sampled, 100.0 * exact / sampled, 100.0 * near_tie / sampled,
                 100.0 * (sampled - exact - near_tie) / sampled);
    CHECK(unreached == 0);
    CHECK(sampled - exact - near_tie < sampled / 200);   // fewer than 0.5% wrong
}

}   // namespace

int main(int argc, char **argv)
{
    if (argc != 2) {
        std::fprintf(stderr, "usage: test_surface REFERENCE.bin\n");
        return 2;
    }
    std::ifstream in(argv[1], std::ios::binary);
    int32_t h[3] = {};
    in.read(reinterpret_cast<char *>(h), sizeof h);
    const int N = SURFACE_FACE * SURFACE_SUPERSAMPLE;
    CHECK(in && h[0] == SURFACE_CONFIGS && h[1] == SURFACE_PARTICLES && h[2] == N);
    if (g_failures)
        return test_result("surface");

    std::unique_ptr<Device> dev;
    try {
        dev = Device::create_headless();
    } catch (const GpuError &e) {
        std::fprintf(stderr, "surface: no GPU (%s); skipped\n", e.what());
        return 77;
    }

    for (int c = 0; c < SURFACE_CONFIGS; ++c) {
        std::fprintf(stderr, "config %d\n", c);
        SimParams sp;
        surface_config(sp, c);
        Sim sim(*dev, sp);
        for (int k = 0; k < ADVECT_CALLS; ++k)
            sim.step(ADVECT_SUBSTEPS);
        sim.build_surface();
        check_flood(sim.surface()->read_ids(), sim.read_particles(), N, sp.aniso);

        // The surface against fluid_advect's, at random directions, nearest texel in each grid.
        std::vector<uint8_t> want(std::size_t(6) * N * N * 4);
        in.read(reinterpret_cast<char *>(want.data()), std::streamsize(want.size()));
        const std::vector<float> got = sim.surface()->colour().read(0);
        // Pointwise, the nearest texels of the two grids lie up to about a texel
        // apart, which on these rough surfaces is most of the difference
        // (fluid_advect's surface against itself shifted by up to half a texel:
        // 78% within 2/255, mean 2.6/255, in config 0). Region means (32 x 16
        // equal-area bins, ~400 samples each) are what must agree.
        std::mt19937 rng(1);
        std::normal_distribution<double> g(0, 1);
        const int samples = 200000, BX = 32, BY = 16;
        std::vector<double> bins(std::size_t(BX) * BY * 7, 0.0);   // got rgb, want rgb, count
        int close = 0;
        double sum = 0;
        for (int s = 0; s < samples; ++s) {
            Vec3 d{g(rng), g(rng), g(rng)};
            const double l = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
            d = {d.x / l, d.y / l, d.z / l};
            const FacePoint fp = cube_face_point(d);
            auto texel = [&](double v) { return std::clamp(int(std::floor((v * 0.5 + 0.5) * N)), 0, N - 1); };
            const std::size_t ge = ((std::size_t(fp.face) * N + std::size_t(texel(fp.b))) * N + std::size_t(texel(fp.a))) * 4;
            const double sa = std::tan(fp.a * 3.14159265358979 / 4), sb = std::tan(fp.b * 3.14159265358979 / 4);
            const std::size_t we = ((std::size_t(fp.face) * N + std::size_t(texel(sb))) * N + std::size_t(texel(sa))) * 4;
            const int bx = std::min(BX - 1, int((longitude(d) / (2 * 3.14159265358979) + 0.5) * BX));
            const int by = std::min(BY - 1, int((d.y * 0.5 + 0.5) * BY));   // equal-area rows
            double *bin = &bins[(std::size_t(by) * BX + std::size_t(bx)) * 7];
            double worst = 0;
            for (int k = 0; k < 3; ++k) {
                worst = std::max(worst, std::fabs(double(got[ge + k]) - want[we + k] / 255.0));
                bin[k] += got[ge + k];
                bin[3 + k] += want[we + k] / 255.0;
            }
            bin[6] += 1;
            sum += worst;
            if (worst <= 2.5 / 255)
                ++close;
        }
        double bin_mean = 0, bin_worst = 0;
        for (int b = 0; b < BX * BY; ++b) {
            const double *bin = &bins[std::size_t(b) * 7];
            double w = 0;
            for (int k = 0; k < 3; ++k)
                w = std::max(w, std::fabs(bin[k] - bin[3 + k]) / bin[6]);
            bin_mean += w / (BX * BY);
            bin_worst = std::max(bin_worst, w);
        }
        std::fprintf(stderr, "  surface vs fluid_advect: pointwise %.1f%% within 2/255, mean %.2f/255; "
                             "region means differ by %.2f/255 on average, at worst %.2f/255\n",
                     100.0 * close / samples, 255 * sum / samples, 255 * bin_mean, 255 * bin_worst);
        CHECK(sum / samples < 6.0 / 255);
        CHECK(bin_mean < 0.6 / 255);
        // ~400 samples of a rough field per bin, and fluid_advect seeds with a race
        // (which of two particles in a texel keeps it), which moved the worst bin
        // by 1.3/255 between runs before Ecumene made its own seeding fixed.
        CHECK(bin_worst < 4.0 / 255);

        // On, with the particles reading the surface back.
        for (int k = 0; k < ADVECT_CALLS; ++k) {
            sim.build_surface();
            sim.step(ADVECT_SUBSTEPS);
        }
        std::vector<float> wp(std::size_t(SURFACE_PARTICLES) * 12);
        in.read(reinterpret_cast<char *>(wp.data()), std::streamsize(wp.size() * 4));
        const std::vector<float> gp = sim.read_particles();
        double pos = 0, value = 0;
        int off = 0;
        for (int i = 0; i < SURFACE_PARTICLES; ++i) {
            const float *a = &gp[std::size_t(i) * 12], *b = &wp[std::size_t(i) * 12];
            for (int k = 0; k < 3; ++k)
                pos = std::max(pos, double(std::fabs(a[k] - b[k])));
            double v = 0;
            for (int k = 4; k < 12; ++k)
                if (k != 8)
                    v = std::max(v, double(std::fabs(a[k] - b[k])));
            value = std::max(value, v);
            if (v > 2.0 / 255)
                ++off;
        }
        const double r0 = std::sqrt(4 * 3.14159265358979 / SURFACE_PARTICLES);
        std::fprintf(stderr, "  particles after reading the surface back: worst position %.2e spacings, worst value "
                             "%.3f, %.1f%% beyond 2/255\n", pos / r0, value, 100.0 * off / SURFACE_PARTICLES);
        CHECK(pos / r0 < 1e-2);
        CHECK(off < SURFACE_PARTICLES / 10);
    }
    CHECK(bool(in));
    return test_result("surface");
}
