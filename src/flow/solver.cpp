#include "flow/solver.hpp"

#include <algorithm>
#include <utility>

namespace ecumene::flow {

namespace {
constexpr int kCoarsest = 16;
constexpr float kJacobi = 0.8f;

std::size_t cells(int n) { return std::size_t(6) * std::size_t(n) * std::size_t(n); }

Kernel::Layout layout(int sampled, int read_buffers, int written, int buffers, int tx, int ty)
{
    Kernel::Layout l;
    l.sampled = sampled;
    l.read_buffers = read_buffers;
    l.written = written;
    l.buffers = buffers;
    l.uniforms = 1;
    l.threads_x = tx;
    l.threads_y = ty;
    return l;
}
}   // namespace

Solver::Solver(Device &device, const SolverParams &p) : device_(device), p_(p)
{
    kappa2_ = 1 / (p.deformRadius * p.deformRadius);
    for (int n = p.res; n >= kCoarsest; n /= 2) {
        psi_.push_back(std::make_unique<Buffer>(device_, cells(n) * 4));
        tmp_.push_back(std::make_unique<Buffer>(device_, cells(n) * 4));
        rhs_.push_back(std::make_unique<Buffer>(device_, cells(n) * 4));
    }
    levels_ = int(psi_.size());
    for (auto &b : q_)
        b = std::make_unique<Buffer>(device_, cells(p.res) * 4);
    for (auto &b : vel_)
        b = std::make_unique<Buffer>(device_, cells(p.res) * 16);
    total_ = std::make_unique<Buffer>(device_, cells(p.res) * 16);
    dummy_ = std::make_unique<Buffer>(device_, 16);
    cube_ = std::make_unique<Cube>(device_, p.res, Format::RGBA32F);
    mg_ = std::make_unique<Kernel>(device_, "solver_mg", layout(0, 3, 0, 1, 16, 16));
    vel_kernel_ = std::make_unique<Kernel>(device_, "solver_vel", layout(0, 1, 0, 1, 16, 16));
    bake_ = std::make_unique<Kernel>(device_, "solver_bake", layout(1, 5, 0, 1, 16, 16));
    advect_ = std::make_unique<Kernel>(device_, "solver_advect", layout(1, 5, 0, 1, 16, 16));
    Kernel::Layout cl;
    cl.read_buffers = 1;
    cl.written = 1;
    cl.threads_x = cl.threads_y = 16;
    copy_ = std::make_unique<Kernel>(device_, "solver_cube", cl);
    fill_ = std::make_unique<Kernel>(device_, "fill", layout(0, 0, 0, 1, 256, 1));
    coarse_ = std::make_unique<Kernel>(device_, "solver_coarse", layout(0, 1, 0, 2, 1024, 1));
    clear();
}

Solver::~Solver() = default;

void Solver::fill(Buffer &b, std::size_t words)
{
    struct {
        uint32_t value;
    } zero{0};
    Bindings fb;
    fb.buffers = {&b};
    fb.uniforms = {{&zero, sizeof zero}};
    fill_->run_items(fb, words);
}

void Solver::clear()
{
    for (int l = 0; l < levels_; ++l)
        fill(*psi_[l], cells(p_.res >> l));
    for (auto &b : q_)
        fill(*b, cells(p_.res));
    for (auto &b : vel_)
        fill(*b, cells(p_.res) * 4);
    fill(*total_, cells(p_.res) * 4);
    Bindings b;
    b.read_buffers = {vel_[cur_vel_].get()};
    b.written = {cube_.get()};
    copy_->run_faces(b);
}

// `count` pairs of Jacobi sweeps on one level; psi_ ends up holding the result.
void Solver::sweep(int l, int count)
{
    const int N = p_.res >> l;
    struct {
        int32_t n, mode;
        float kappa2, omega;
    } u{N, 0, kappa2_, kJacobi};
    const Buffer &rhs = l == 0 ? *q_[cur_] : *rhs_[std::size_t(l)];
    if (coarse_kernel && l == levels_ - 1) {
        struct {
            int32_t n, iters;
            float kappa2, omega;
        } c{N, 2 * count, kappa2_, kJacobi};
        Bindings b;
        b.read_buffers = {&rhs};
        b.buffers = {psi_[std::size_t(l)].get(), tmp_[std::size_t(l)].get()};
        b.uniforms = {{&c, sizeof c}};
        coarse_->run_items(b, 1024);
        return;
    }
    for (int i = 0; i < 2 * count; ++i) {
        const bool odd = i & 1;
        Bindings b;
        b.read_buffers = {odd ? tmp_[std::size_t(l)].get() : psi_[std::size_t(l)].get(), &rhs, dummy_.get()};
        b.buffers = {odd ? psi_[std::size_t(l)].get() : tmp_[std::size_t(l)].get()};
        b.uniforms = {{&u, sizeof u}};
        mg_->run_all_faces(b, N);
    }
}

void Solver::v_cycle()
{
    for (int l = 0; l + 1 < levels_; ++l) {
        sweep(l, 1);
        struct {
            int32_t n, mode;
            float kappa2, omega;
        } u{p_.res >> (l + 1), 1, kappa2_, kJacobi};
        Bindings b;
        b.read_buffers = {psi_[std::size_t(l)].get(), l == 0 ? q_[cur_].get() : rhs_[std::size_t(l)].get(),
                          dummy_.get()};
        b.buffers = {rhs_[std::size_t(l) + 1].get()};
        b.uniforms = {{&u, sizeof u}};
        mg_->run_all_faces(b, p_.res >> (l + 1));
        fill(*psi_[std::size_t(l) + 1], cells(p_.res >> (l + 1)));
    }
    sweep(levels_ - 1, 8);
    for (int l = levels_ - 2; l >= 0; --l) {
        const int n = p_.res >> l;
        struct {
            int32_t n, mode;
            float kappa2, omega;
        } u{n, 2, kappa2_, kJacobi};
        Bindings b;
        b.read_buffers = {psi_[std::size_t(l)].get(), dummy_.get(), psi_[std::size_t(l) + 1].get()};
        b.buffers = {tmp_[std::size_t(l)].get()};
        b.uniforms = {{&u, sizeof u}};
        mg_->run_all_faces(b, n);
        std::swap(psi_[std::size_t(l)], tmp_[std::size_t(l)]);
        sweep(l, 1);
    }
}

void Solver::update_velocity()
{
    struct {
        int32_t n;
    } u{p_.res};
    Bindings b;
    b.read_buffers = {psi_[0].get()};
    b.buffers = {vel_[1 - cur_vel_].get()};
    b.uniforms = {{&u, sizeof u}};
    vel_kernel_->run_all_faces(b, p_.res);
    cur_vel_ = 1 - cur_vel_;
    Bindings c;
    c.read_buffers = {vel_[cur_vel_].get()};
    c.written = {cube_.get()};
    copy_->run_faces(c);
}

void Solver::step(float dt, const Buffer &jet, const Buffer &palette, const Buffer &flow)
{
    const int N = p_.res;
    {
        struct {
            int32_t n;
            float force, heating;
        } u{N, p_.force, p_.dayNight * 0.6f * p_.jetSpeed * (6 + kappa2_) * std::max(1 / p_.dragTime, p_.jetSpeed)};
        Bindings b;
        b.sampled = {{cube_.get(), Filter::Linear}};
        b.read_buffers = {&jet, &palette, &flow, vel_[cur_vel_].get(), vel_[1 - cur_vel_].get()};
        b.buffers = {total_.get()};
        b.uniforms = {{&u, sizeof u}};
        bake_->run_all_faces(b, N);
    }
    {
        struct {
            int32_t n;
            float dt, drag;
        } u{N, dt, p_.dragTime > 0 ? 1 / p_.dragTime : 0.0f};
        Bindings b;
        b.sampled = {{cube_.get(), Filter::Linear}};
        b.read_buffers = {&jet, &palette, &flow, total_.get(), q_[cur_].get()};
        b.buffers = {q_[1 - cur_].get()};
        b.uniforms = {{&u, sizeof u}};
        advect_->run_all_faces(b, N);
        cur_ = 1 - cur_;
    }
    v_cycle();
    update_velocity();
}

void Solver::set_q(const std::vector<float> &q) { q_[cur_]->upload(q); }

void Solver::solve(int cycles)
{
    for (int i = 0; i < cycles; ++i)
        v_cycle();
    update_velocity();
}

std::vector<float> Solver::read_psi() const { return psi_[0]->read<float>(); }
std::vector<float> Solver::read_velocity() const { return vel_[cur_vel_]->read<float>(); }

}   // namespace ecumene::flow
