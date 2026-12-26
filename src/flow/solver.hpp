// Equivalent-barotropic vorticity solver on Ecumene's equi-angular grid. The
// jets stay prescribed; this evolves only a disturbance q' on them:
//     D/Dt (Q(lat) + q') = forcing - drag q',   (L - k^2) psi' = q'
// where Q = f + the jets' vorticity, D/Dt follows jets + vortices + psi', L is
// the Laplacian and 1/k the deformation radius. Advection is semi-Lagrangian
// and the inversion one multigrid cycle per step, warm-started.
// Lifted from fluid_advect (src/solver.*, 6f601ac), with the operator
// re-derived for the equi-angular faces (shaders/solver_mg.comp) and every
// field in a storage buffer; the velocity is copied into a cube for the flow.
#pragma once

#include <memory>
#include <vector>

#include "core/gpu.hpp"

namespace ecumene::flow {

struct SolverParams {
    int res = 256;               // cells per face edge
    float deformRadius = 0.04f;  // radians; a property of the planet
    float dragTime = 30.0f;      // damping of q'
    float dayNight = 0.0f;       // a locked giant's heating by its star, 0..1
    float jetSpeed = 0.5f;       // radians per time unit, the scale of that flow
    float force = 0.5f;          // 1/time: pull of q' towards the convective spots' vorticity
};

class Solver {
  public:
    Solver(Device &device, const SolverParams &p);
    ~Solver();

    void clear();
    // One step of dt. Needs the flow's jet table, palette table and parameter
    // block (Sim's); the flow's mask for turbulence is ignored.
    void step(float dt, const Buffer &jet, const Buffer &palette, const Buffer &flow);
    // xyz u', w psi': what the flow reads (flow.glsl, uSolverTex).
    const Cube &velocity() const { return *cube_; }

    // For the analytic checks: sets q', solves, reads psi or u. Fields are 6 N^2
    // values, faces in order, rows from the top.
    void set_q(const std::vector<float> &q);
    void solve(int cycles);
    std::vector<float> read_psi() const;
    std::vector<float> read_velocity() const;   // 4 values per cell
    int res() const { return p_.res; }
    const Buffer &wind() const { return *total_; }   // xyz: all that carries the vorticity, the jets too
    float kappa2() const { return kappa2_; }

    // false: the coarsest level's sweeps as one dispatch each per face, as
    // before solver_coarse.comp; for the test that the two agree bit for bit.
    bool coarse_kernel = true;

  private:
    void v_cycle();
    void sweep(int level, int count);
    void update_velocity();
    void fill(Buffer &b, std::size_t words);

    Device &device_;
    SolverParams p_;
    float kappa2_ = 0;
    int levels_ = 0;
    std::vector<std::unique_ptr<Buffer>> psi_, tmp_, rhs_;   // per level
    std::unique_ptr<Buffer> q_[2], vel_[2], total_, dummy_;
    int cur_ = 0, cur_vel_ = 0;
    std::unique_ptr<Cube> cube_;
    std::unique_ptr<Kernel> mg_, vel_kernel_, bake_, advect_, copy_, fill_, coarse_;
};

}   // namespace ecumene::flow
