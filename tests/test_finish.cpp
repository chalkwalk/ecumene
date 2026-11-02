// The finished maps, lifted from fluid_advect: band limit (blur), haze
// (veil), relief and normals, and the occlusion. Compared with fluid_advect's
// (tools/finish_reference.cpp) at random directions, nearest texel in each
// grid; the grids differ, so the bounds are statistical (see each). Normals
// are compared as tilts in the east-north frame, fluid_advect's taken at its
// own texel centre (its maps are object space).
// Skipped (77) with no GPU.

#include <algorithm>
#include <cstdlib>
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
}   // namespace

int main(int argc, char **argv)
{
    if (argc != 2) {
        std::fprintf(stderr, "usage: test_finish REFERENCE.bin\n");
        return 2;
    }
    std::ifstream in(argv[1], std::ios::binary);
    int32_t h[2] = {};
    in.read(reinterpret_cast<char *>(h), sizeof h);
    const int N = SURFACE_FACE * SURFACE_SUPERSAMPLE;
    CHECK(in && h[0] == SURFACE_CONFIGS && h[1] == N);
    if (g_failures)
        return test_result("finish");
    std::unique_ptr<Device> dev;
    try {
        dev = Device::create_headless();
    } catch (const GpuError &e) {
        std::fprintf(stderr, "finish: no GPU (%s); skipped\n", e.what());
        return 77;
    }
    const std::size_t texels = std::size_t(6) * N * N;
    for (int c = 0; c < SURFACE_CONFIGS; ++c) {
        std::vector<uint8_t> want_colour(texels * 4);
        std::vector<uint16_t> rh(texels), nh(texels * 4);
        in.read(reinterpret_cast<char *>(want_colour.data()), std::streamsize(want_colour.size()));
        in.read(reinterpret_cast<char *>(rh.data()), std::streamsize(rh.size() * 2));
        in.read(reinterpret_cast<char *>(nh.data()), std::streamsize(nh.size() * 2));
        std::vector<float> want_relief(texels), want_normal(texels * 4);
        std::transform(rh.begin(), rh.end(), want_relief.begin(), half_to_float);
        std::transform(nh.begin(), nh.end(), want_normal.begin(), half_to_float);

        SimParams sp;
        finish_config(sp, c);
        Sim sim(*dev, sp);
        for (int k = 0; k < ADVECT_CALLS; ++k)
            sim.step(ADVECT_SUBSTEPS);
        sim.build_surface();
        sim.finish();
        const std::vector<float> colour = sim.colour().read(0), relief = sim.relief().read(0),
                                 normal = sim.normal().read(0);

        std::mt19937 rng(2);
        std::normal_distribution<double> g(0, 1);
        const int samples = 50000;
        double col_err = 0, rel_err = 0, rel_rms = 0, tilt_err = 0, tilt_rms = 0, occ_err = 0;
        for (int s = 0; s < samples; ++s) {
            Vec3 d{g(rng), g(rng), g(rng)};
            const double l = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
            d = {d.x / l, d.y / l, d.z / l};
            if (std::fabs(d.y) > 0.99)
                continue;   // the poles: tangent frames turn fast there
            const FacePoint fp = cube_face_point(d);
            auto texel = [&](double v) { return std::clamp(int(std::floor((v * 0.5 + 0.5) * N)), 0, N - 1); };
            const std::size_t ge = (std::size_t(fp.face) * N + std::size_t(texel(fp.b))) * N + std::size_t(texel(fp.a));
            const double sa = std::tan(fp.a * 3.14159265358979 / 4), sb = std::tan(fp.b * 3.14159265358979 / 4);
            const std::size_t we = (std::size_t(fp.face) * N + std::size_t(texel(sb))) * N + std::size_t(texel(sa));
            double cw = 0;
            for (int k = 0; k < 3; ++k)
                cw = std::max(cw, std::fabs(double(colour[ge * 4 + std::size_t(k)]) - want_colour[we * 4 + std::size_t(k)] / 255.0));
            col_err += cw;
            rel_err += std::pow(relief[ge] - want_relief[we], 2);
            rel_rms += std::pow(want_relief[we], 2);
            // fluid_advect's normals are object space: into east, north, up at
            // the centre of its texel (not at d: the tilts are far smaller than
            // half a texel).
            const Vec3 t = cube_map_texel_direction(fp.face, texel(sa), texel(sb), N);
            Vec3 e{t.z, 0, -t.x};
            const double el = std::sqrt(e.x * e.x + e.z * e.z);
            e = {e.x / el, 0, e.z / el};
            const Vec3 n{t.y * e.z - t.z * e.y, t.z * e.x - t.x * e.z, t.x * e.y - t.y * e.x};
            const float *wn = &want_normal[we * 4];
            const Vec3 o{2.0 * wn[0] - 1, 2.0 * wn[1] - 1, 2.0 * wn[2] - 1};
            const double wx = o.x * e.x + o.y * e.y + o.z * e.z, wy = o.x * n.x + o.y * n.y + o.z * n.z;
            const float *gn = &normal[ge * 4];
            tilt_err += std::pow(gn[0] - wx, 2) + std::pow(gn[1] - wy, 2);
            tilt_rms += wx * wx + wy * wy;
            occ_err += std::fabs(gn[3] - wn[3]);
        }
        col_err /= samples;
        occ_err /= samples;
        const double rel = std::sqrt(rel_err / rel_rms), tilt = std::sqrt(tilt_err / tilt_rms);
        std::fprintf(stderr,
                     "config %d: colour mean worst-channel difference %.2f/255; relief rms difference %.1f%% of "
                     "its rms (%.2f km); normal tilt rms difference %.1f%% of its rms (%.2e); occlusion mean "
                     "difference %.4f\n",
                     c, 255 * col_err, 100 * rel, std::sqrt(rel_rms / samples), 100 * tilt,
                     std::sqrt(tilt_rms / samples), occ_err);
        // Bounds from fluid_advect's own maps against themselves shifted by up to
        // half a texel (the two grids' nearest texels lie about that far apart):
        // relief 10.3% / 5.3% of its rms, tilt 17.2% / 21.8%, in configs 0 / 1;
        // unblurred colour 2.6/255 in config 0 (tests/test_surface.cpp).
        CHECK(255 * col_err < 4.0);
        CHECK(rel < 0.12);
        CHECK(tilt < 0.25);
        CHECK(occ_err < 0.03);
    }
    return test_result("finish");
}
