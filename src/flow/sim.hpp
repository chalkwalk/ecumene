// The flow simulation on the GPU: the analytic flow (FlowModel), and particles
// carried by it, which keep their material's colour, cloud-top height and
// anomaly and stretch into ellipses (shaders/advect.comp). Lifted from
// fluid_advect's Planet (src/planet.*, 6f601ac): its parameters, particle
// seeding and step. The Voronoi surface, the solver and the relief come later
// (ROADMAP.md, The lift).
//
// Changed from fluid_advect: the vortices' velocities (what the rest of the
// flow does to each) are read back at the end of every step and applied at the
// start of the next, always; fluid_advect picks them up only if the GPU has
// finished (it nearly always has), which made runs depend on timing. A bake
// must not.
#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "core/gpu.hpp"
#include "flow/flow_model.hpp"
#include "flow/solver.hpp"
#include "flow/surface.hpp"

namespace ecumene::flow {

struct SimParams {
    FlowParams flow;
    int particles = 200000;
    int faceRes = 256;            // output resolution per cube face
    int supersample = 2;          // the Voronoi is built at faceRes * supersample
    float softness = 0.5f;        // Voronoi edge blending, in units of the particle spacing
    int jfaStart = 0;             // 0: picked from the particle spacing
    float blur = 0.9f;            // final Gaussian band limit, sigma in output pixels (0 = off)
    float veil = 0.0f;            // high haze: how much of the fine detail it hides, 0..1
    float veilScale = 0.02f;      // the haze's blur, radians on the planet
    float cavity = 0.4f;          // darkening (occlusion) where the surroundings stand higher
    float exaggeration = 1.0f;    // on the normals' slopes
    float dt = 0.01f;
    float relaxTime = 60.0f;      // time for band material to forget its colour (e-folding)
    float recoverTime = 150.0f;   // time for storm material to become band material
    float lifeMin = 20.0f, lifeMax = 60.0f;
    float colourNoise = 0.06f;    // coherent brightness variation of the initial colours
    float diffuseTime = 20.0f;    // particle colour diffusion time (0 = off)
    bool aniso = true;            // particles carry ellipses stretched by the flow
    float maxAspect = 6.0f;       // cap on the ellipses' aspect ratio
    float shapeRelax = 0.3f;      // 1/time: ellipses relax back towards circles
    float eventAmp = 4.5f;        // convective plumes' anomaly, in units of the band colour spread
    int eventGrid = 24;           // event cells per cube-face edge
    float eventRate = 0.5f;       // chance per cell per event window
    float eventSize = 1.0f;       // multiplier on the plumes' radius
    float eventBright = 0.5f;     // fraction of plumes that are bright
    float segregate = 0.0f;       // 1/time: material unlike its surroundings grows more so
    // Two cloud decks: an upper ammonia cloud of opacity alpha over a coloured
    // lower deck; opacity relaxes to alpha_eq(lat) + cloudGain * dAlpha(lat) * anomaly.
    bool decks = false;
    float cloudGain = 1.0f;
    float deckDepth = 1.0f;       // lower deck below the band level, in height units (reliefKm)
    float cloudThick = 1.5f;      // height an opaque upper deck adds
    float cloudDiffuseTime = 12.0f;  // upper-cloud depth diffusion time (0 = off)
    // The body, in physical units (defaults: Jupiter).
    float reliefKm = 10.0f;
    float geo = 1.0f;             // multiplier on the geostrophic height
    float radiusKm = 71492.0f;
    float rotationHours = 9.925f;
    float gravity = 24.79f;       // m/s^2
    float jetPeakMs = 150.0f;     // real speed of the fastest model jet
    float dayNight = 0.0f;        // a locked giant's day against its night, 0..1
    float hotEastDeg = 0.0f;      // how far east of noon (+X) it is hottest
    // Under steam, what day and night look like: clear gas and cloud. w: how far
    // they stand in for a hot giant's dark day and pale night.
    float dayColour[4] = {0, 0, 0, 0}, nightColour[4] = {0, 0, 0, 0};
    bool solver = false;          // barotropic solver instead of meanders, turbulence and eddies
    SolverParams solverParams;
};

// Rotation rate in model units: a time unit is the time the fastest jet,
// jetSpeed rad/unit, takes to do what jetPeakMs does on the real radius.
float planet_omega(const SimParams &p);
// km of geostrophic height per unit of sin(lat) * psi.
float geo_km_per_psi(const SimParams &p);
// What fluid_advect's Planet::reset does to the parameters before the flow
// starts: jetPeakMs from the wind table, if there is one, and planetOmega.
void prepare(SimParams &p);

// Particles as fluid_advect seeds them: 12 floats each (position and packed
// shape, colour and relax weight, life, height, anomaly, cloud).
std::vector<float> seed_particles(const FlowModel &flow, const SimParams &p);

// Mirrors `Advect` in shaders/advect.comp (std140).
struct AdvectUniforms {
    float life[2];
    int32_t count;
    float dt;
    uint32_t frame;
    float relax, recover;
    int32_t have_surface;
    float diffuse, diffuse_lod;
    int32_t aniso;
    float r0, shape_relax, max_aspect, event_amp;
    int32_t event_grid;
    float event_rate, event_size, event_bright, segregate;
    int32_t decks;
    float cloud_gain, deck_depth, cloud_thick, cloud_diffuse;
    float day_night, hot_x, hot_z;
    float day_colour[4], night_colour[4];
};

class Sim {
  public:
    // Prepares the parameters (prepare()), starts the flow and seeds the particles.
    Sim(Device &device, const SimParams &params);
    ~Sim();

    // `substeps` steps of dt: the flow model, then the particles.
    void step(int substeps);
    // Builds the Voronoi surface from the particles (faceRes * supersample a
    // face); from then on the particles read it back (diffusion, respawning).
    void build_surface();
    const Surface *surface() const { return surface_.get(); }
    // From the built surface, the finished maps at faceRes * supersample a
    // face: colour band-limited and veiled (RGBA8, with mips); relief in km
    // (R32F); normals in tangent space, w the occlusion (RGBA32F).
    void finish();
    const Cube &colour() const { return *final_; }
    const Cube &relief() const { return *relief_; }
    const Cube &normal() const { return *normal_; }

    const SimParams &params() const { return params_; }
    const FlowModel &flow() const { return flow_; }
    Buffer &particles() { return *particles_; }
    std::vector<float> read_particles() const;
    // The flow's tables and parameter block, as kernels bind them.
    const Buffer &jet_table() const { return *jet_; }
    const Buffer &palette_table() const { return *palette_; }
    const Buffer &flow_block() const { return *flow_block_; }
    const Cube &solver_cube() const { return solver_ ? solver_->velocity() : *blank_solver_; }
    const Solver *solver() const { return solver_.get(); }
    uint32_t frame() const { return frame_; }

  private:
    void upload_flow();
    void request_vortex_velocities();

    Device &device_;
    SimParams params_;
    FlowModel flow_;
    uint32_t frame_ = 0;
    std::unique_ptr<Surface> surface_;
    bool have_surface_ = false;
    std::unique_ptr<Buffer> jet_, palette_, flow_block_, particles_, vortex_vel_;
    std::unique_ptr<Solver> solver_;
    std::unique_ptr<Cube> blank_solver_, blank_;   // bound where there is no solver or no surface yet
    std::unique_ptr<Kernel> advect_, vortex_kernel_, blur_, veil_, relief_kernel_;
    std::unique_ptr<Cube> blurred_, final_, relief_, normal_;
    std::vector<float> vortex_vel_read_;
    std::vector<uint32_t> vortex_gens_;
    bool vortex_pending_ = false;
};

}   // namespace ecumene::flow
