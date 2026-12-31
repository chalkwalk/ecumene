// The barotropic solver on the equi-angular grid, against analytic answers
// (fluid_advect's --solver-test, 6f601ac, on Ecumene's grid):
//  - inverting (L - k^2) psi = q for sector harmonics q = Y(m, m), m = 2, 6, 16:
//    psi = -q / (m (m + 1) + k^2), within 0.2% after 6 multigrid cycles;
//  - the velocity of the m = 2 solution, within 0.2%;
//  - a Rossby wave (m = 4) on a rotating sphere with no jets: its phase speed
//    -2 Omega m / (m (m + 1) + k^2), within 1%.
// Skipped (77) with no GPU.

#include <algorithm>
#include <chrono>
#include <fstream>
#include <cmath>
#include <cstring>
#include <vector>

#include "check.hpp"
#include "core/cube.hpp"
#include "core/gpu.hpp"
#include "flow/sim.hpp"
#include "flow/solver.hpp"
#include "surface_configs.inc"

using namespace ecumene;
using namespace ecumene::flow;

namespace {

std::vector<float> field(int N, int m, float phase)
{
    std::vector<float> f(std::size_t(6) * N * N);
    for (int fc = 0; fc < 6; ++fc)
        for (int y = 0; y < N; ++y)
            for (int x = 0; x < N; ++x) {
                const Vec3 d = cube_texel_direction(fc, x, y, N);
                const double r = std::sqrt(d.x * d.x + d.z * d.z);
                f[(std::size_t(fc) * N + std::size_t(y)) * N + std::size_t(x)] =
                    float(std::pow(r, m) * std::cos(m * std::atan2(d.x, d.z) + phase));
            }
    return f;
}

// Angular distances between the same particles in two runs, in particle spacings, sorted.
std::vector<double> distances(const std::vector<float> &a, const std::vector<float> &b, int n)
{
    const double r0 = std::sqrt(4 * 3.14159265358979 / n);
    std::vector<double> d(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) {
        const float *p = &a[std::size_t(i) * 12], *q = &b[std::size_t(i) * 12];
        const double dot = double(p[0]) * q[0] + double(p[1]) * q[1] + double(p[2]) * q[2];
        const double cx = double(p[1]) * q[2] - double(p[2]) * q[1], cy = double(p[2]) * q[0] - double(p[0]) * q[2],
                     cz = double(p[0]) * q[1] - double(p[1]) * q[0];
        d[std::size_t(i)] = std::atan2(std::sqrt(cx * cx + cy * cy + cz * cz), dot) / r0;
    }
    std::sort(d.begin(), d.end());
    return d;
}

}   // namespace

int main(int argc, char **argv)
{
    std::unique_ptr<Device> dev;
    try {
        dev = Device::create_headless();
    } catch (const GpuError &e) {
        std::fprintf(stderr, "solver: no GPU (%s); skipped\n", e.what());
        return 77;
    }
    const auto t0 = std::chrono::steady_clock::now();
    SolverParams sp;
    Solver s(*dev, sp);
    const int N = s.res();
    const std::size_t cells = std::size_t(6) * N * N;

    for (int m : {2, 6, 16}) {
        const std::vector<float> q = field(N, m, 0.3f);
        const double exact = -1.0 / (double(m * (m + 1)) + s.kappa2());
        s.clear();
        s.set_q(q);
        std::fprintf(stderr, "inversion l = m = %2d, relative error by cycle:", m);
        double err = 0;
        for (int c = 1; c <= 6; ++c) {
            s.solve(1);
            const std::vector<float> psi = s.read_psi();
            double e2 = 0, n2 = 0;
            for (std::size_t i = 0; i < cells; ++i) {
                e2 += std::pow(psi[i] - exact * q[i], 2);
                n2 += std::pow(exact * q[i], 2);
            }
            err = std::sqrt(e2 / n2);
            std::fprintf(stderr, " %.2e", err);
        }
        std::fprintf(stderr, "\n");
        CHECK(err < 0.002);
    }

    {   // psi = a (z^2 - x^2) from the m = 2 mode: ambient gradient 2 a (-x, 0, z), u = p x grad.
        s.clear();
        s.set_q(field(N, 2, 0.0f));
        const double a = -1.0 / (6 + s.kappa2());
        s.solve(6);
        const std::vector<float> u = s.read_velocity();
        double e2 = 0, n2 = 0;
        for (int fc = 0; fc < 6; ++fc)
            for (int y = 0; y < N; ++y)
                for (int x = 0; x < N; ++x) {
                    const Vec3 d = cube_texel_direction(fc, x, y, N);
                    const double gx = -2 * a * d.x, gz = 2 * a * d.z;
                    const double ue[3] = {d.y * gz, d.z * gx - d.x * gz, -d.y * gx};
                    const float *v = &u[((std::size_t(fc) * N + std::size_t(y)) * N + std::size_t(x)) * 4];
                    for (int k = 0; k < 3; ++k) {
                        e2 += std::pow(v[k] - ue[k], 2);
                        n2 += ue[k] * ue[k];
                    }
                }
        const double err = std::sqrt(e2 / n2);
        std::fprintf(stderr, "velocity of l = m = 2: relative error %.2e\n", err);
        CHECK(err < 0.002);
    }

    {   // A Rossby wave: no jets, no vortices, no eddies; the background PV is f.
        SimParams p;
        p.flow.jetSpeed = 0;
        p.flow.eddyAmp = 0;
        p.solver = true;
        prepare(p);
        FlowModel flow;
        flow.init(p.flow);
        flow.setMask(0, 0);
        flow.setMask(2, 0);
        FlowUBO ubo;
        std::memset(&ubo, 0, sizeof ubo);
        flow.pack(ubo);
        Buffer jet(*dev, flow.jetTable().size() * 4), pal(*dev, flow.paletteTable().size() * 4), block(*dev, sizeof ubo);
        jet.upload(flow.jetTable());
        pal.upload(flow.paletteTable());
        block.upload(&ubo, sizeof ubo);

        const int m = 4;
        const double expected = -2.0 * p.flow.planetOmega * m / (double(m * (m + 1)) + s.kappa2());
        const double T = 3.0 * 6.2832 / std::fabs(expected) / 8;   // a good part of a turn, not a whole one
        const int steps = int(std::ceil(T / p.dt));
        s.clear();
        s.set_q(field(N, m, 0.0f));
        s.solve(6);
        for (int i = 0; i < steps; ++i)
            s.step(p.dt, jet, pal, block);
        const std::vector<float> psi = s.read_psi();
        const std::vector<float> c = field(N, m, 0.0f), sn = field(N, m, 1.5708f);
        double pc = 0, ps = 0, norm = 0;
        for (int fc = 0; fc < 6; ++fc)
            for (int y = 0; y < N; ++y)
                for (int x = 0; x < N; ++x) {
                    const std::size_t i = (std::size_t(fc) * N + std::size_t(y)) * N + std::size_t(x);
                    const double area = cube_texel_solid_angle(x, y, N);
                    pc += area * psi[i] * c[i];
                    ps += area * psi[i] * sn[i];
                    norm += area * c[i] * c[i];
                }
        // psi = -A cos(m lon - w t): the projections on cos and -sin give cos and sin of w t.
        const double measured = std::atan2(ps, -pc) / (double(steps) * p.dt);
        const double amp0 = 1.0 / (double(m * (m + 1)) + s.kappa2()), amp = std::hypot(pc, ps) / norm;
        std::fprintf(stderr, "Rossby wave l = m = %d, over t = %.2f: omega %.4f, expected %.4f; amplitude kept %.1f%%\n",
                     m, double(steps) * p.dt, measured, expected, 100 * amp / amp0);
        CHECK(std::fabs(measured / expected - 1) < 0.01);
    }
    {   // The coarsest level in one dispatch (solver_coarse.comp) must give what
        // its sweeps did as separate dispatches, bit for bit (on Metal, but for rounding).
        Solver old(*dev, sp);
        old.coarse_kernel = false;
        s.clear();
        old.clear();
        const std::vector<float> q = field(N, 6, 0.3f);
        s.set_q(q);
        old.set_q(q);
        s.solve(3);
        old.solve(3);
        auto apart = [](const std::vector<float> &a, const std::vector<float> &b) {   // the worst, over the rms
            CHECK(a.size() == b.size() && !a.empty());
            double worst = 0, sum = 0;
            for (std::size_t i = 0; i < std::min(a.size(), b.size()); ++i) {
                worst = std::max(worst, std::fabs(double(a[i]) - double(b[i])));
                sum += double(b[i]) * double(b[i]);
            }
            return worst / std::sqrt(sum / double(b.size()));
        };
        const auto psi = s.read_psi(), psi0 = old.read_psi(), v = s.read_velocity(), v0 = old.read_velocity();
        const bool same = psi == psi0 && v == v0;
        const double dpsi = apart(psi, psi0), dv = apart(v, v0);
        std::fprintf(stderr, "coarse level in one dispatch: %s (psi %.2e, velocity %.2e of the rms)\n",
                     same ? "bit for bit as before" : "differs", dpsi, dv);
        CHECK(same || (kLooseGpu && dpsi < 1e-4 && dv < 1e-4));
    }
    if (argc == 2) {
        // A whole run with the solver, against fluid_advect's (tools/solver_reference.cpp).
        // The grids differ, so the solved flows differ a little; the yardstick is
        // what the solver does at all: the same run without it.
        std::ifstream in(argv[1], std::ios::binary);
        int32_t h[2] = {};
        in.read(reinterpret_cast<char *>(h), sizeof h);
        CHECK(in && h[0] == SURFACE_PARTICLES && h[1] == SOLVER_CALLS);
        std::vector<float> want(std::size_t(SURFACE_PARTICLES) * 12);
        in.read(reinterpret_cast<char *>(want.data()), std::streamsize(want.size() * 4));
        CHECK(bool(in));
        SimParams with, without;
        solver_config(with);
        solver_config(without);
        without.solver = false;
        Sim a(*dev, with), b(*dev, without);
        for (int k = 0; k < SOLVER_CALLS; ++k) {
            a.step(ADVECT_SUBSTEPS);
            b.step(ADVECT_SUBSTEPS);
        }
        const std::vector<float> got = a.read_particles(), plain = b.read_particles();
        uint64_t sum = 1469598103934665603ULL;   // FNV-1a over the particles' bits, to compare builds
        for (float v : got) {
            uint32_t bits;
            std::memcpy(&bits, &v, 4);
            sum = (sum ^ bits) * 1099511628211ULL;
        }
        std::fprintf(stderr, "whole run checksum %016llx\n", static_cast<unsigned long long>(sum));
        const std::vector<double> lift = distances(got, want, SURFACE_PARTICLES),
                                  effect = distances(plain, want, SURFACE_PARTICLES);
        auto pct = [](const std::vector<double> &d, double q) { return d[std::size_t(q * double(d.size() - 1))]; };
        std::fprintf(stderr,
                     "whole run, t = %.2f: Ecumene vs fluid_advect, both with the solver: median %.3f, 90%% %.3f "
                     "spacings; the solver's own effect: median %.3f, 90%% %.3f spacings\n",
                     double(SOLVER_CALLS * ADVECT_SUBSTEPS) * with.dt, pct(lift, 0.5), pct(lift, 0.9),
                     pct(effect, 0.5), pct(effect, 0.9));
        CHECK(pct(effect, 0.5) > 0.05);                    // the solver does something
        CHECK(pct(lift, 0.5) < 0.1 * pct(effect, 0.5));    // and Ecumene's does the same
        CHECK(pct(lift, 0.9) < 0.1 * pct(effect, 0.9));
    }
    std::fprintf(stderr, "(%.1f s)\n",
                 std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
    return test_result("solver");
}
