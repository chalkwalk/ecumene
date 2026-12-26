#include "flow/sim.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <random>

namespace ecumene::flow {

namespace {
constexpr float kPi = 3.14159265358979f;

}   // namespace

float planet_omega(const SimParams &p)
{
    const double omega = 2 * 3.14159265358979 / (p.rotationHours * 3600.0);
    const double speed = p.flow.jetSpeed > 0 ? p.flow.jetSpeed : 0.5;
    return float(omega * speed * p.radiusKm * 1000.0 / p.jetPeakMs);
}

float geo_km_per_psi(const SimParams &p)
{
    const double omega = 2 * 3.14159265358979 / (p.rotationHours * 3600.0);
    const double R = p.radiusKm * 1000.0;
    return float(2 * omega * R * p.jetPeakMs / (p.flow.jetSpeed * p.gravity) / 1000.0);
}

void prepare(SimParams &p)
{
    p.flow.solver = p.solver;
    if (!p.flow.jetStops.empty()) {   // the fastest jet of the wind table is what jetSpeed stands for
        float peak = 1.0f;
        for (const auto &s : p.flow.jetStops)
            peak = std::max(peak, std::fabs(s[1]));
        p.jetPeakMs = peak;
    }
    p.flow.planetOmega = planet_omega(p);
}

std::vector<float> seed_particles(const FlowModel &flow, const SimParams &params)
{
    // Lifted from fluid_advect's Planet::reseedParticles, without the reference image.
    const int n = params.particles;
    std::vector<float> data(size_t(n) * 12);
    std::mt19937 rng(params.flow.seed * 7919u + 17u);
    std::uniform_real_distribution<float> u01(0, 1);
    const float golden = kPi * (3 - std::sqrt(5.0f));
    // Spatially coherent brightness variation (a few random plane waves), which the
    // flow then shears into streaks; per-particle noise would only add grain.
    struct PlaneWave {
        float k[3], ph, amp;
    };
    std::vector<PlaneWave> waves(24);
    std::mt19937 wrng(params.flow.seed * 31u + 5u);
    std::normal_distribution<float> gauss(0, 1);
    for (size_t w = 0; w < waves.size(); ++w) {
        float kmag = 8.0f + 40.0f * u01(wrng);
        float kx = gauss(wrng), ky = gauss(wrng), kz = gauss(wrng), l = std::sqrt(kx * kx + ky * ky + kz * kz);
        waves[w] = {{kx / l * kmag, ky / l * kmag, kz / l * kmag}, 2 * kPi * u01(wrng), 1.0f / std::sqrt(kmag)};
    }
    float ampSum = 0;
    for (auto &w : waves)
        ampSum += w.amp * w.amp;
    const float ampNorm = 1.0f / std::sqrt(0.5f * ampSum);
    auto lum = [](float r, float g, float b) { return 0.3f * r + 0.55f * g + 0.15f * b; };
    for (int i = 0; i < n; ++i) {
        // Fibonacci lattice, jittered by a fraction of the spacing.
        float y = 1 - 2 * (float(i) + 0.25f + 0.5f * u01(rng)) / float(n);
        float r = std::sqrt(std::max(0.0f, 1 - y * y));
        float th = golden * float(i) + 0.3f * (u01(rng) - 0.5f) * 2 * kPi / std::sqrt(float(n));
        float x = r * std::cos(th), z = r * std::sin(th);
        float lat = std::asin(y), lon = std::atan2(x, z);
        Colour c = flow.palette(lat);
        float col[4] = {c.x, c.y, c.z, 1};
        float nsum = 0;
        for (auto &w : waves)
            nsum += w.amp * std::sin(w.k[0] * x + w.k[1] * y + w.k[2] * z + w.ph);
        float j = 1 + params.colourNoise * nsum * ampNorm;
        for (int k = 0; k < 3; ++k)
            col[k] *= j;
        for (const auto &v : flow.vortices()) {
            if (!v.storm)
                continue;
            float de = std::cos(lat) * std::remainder(lon - v.lon, 2 * kPi), dn = lat - v.lat;
            if (de * de / (v.a * v.a) + dn * dn / (v.b * v.b) < 1.0f)
                for (int k = 0; k < 4; ++k)
                    col[k] = v.col[k];
        }
        float life = params.lifeMin + (params.lifeMax - params.lifeMin) * u01(rng);
        float *d = &data[size_t(i) * 12];
        // pos.w: packed ellipse shape (theta 0, stretch 1.0 as halves) = a circle.
        const uint32_t circle = 0x3C000000u;
        d[0] = x;
        d[1] = y;
        d[2] = z;
        std::memcpy(&d[3], &circle, sizeof circle);
        for (int k = 0; k < 4; ++k)
            d[4 + k] = std::clamp(col[k], 0.0f, 1.0f);
        d[8] = life;
        // Height: the band's, plus brighter-than-the-band is higher.
        d[9] = std::clamp(flow.bandHeight(lat) + 4.0f * (lum(col[0], col[1], col[2]) - lum(c.x, c.y, c.z)), -1.5f, 1.5f);
        // Anomaly: brightness relative to the band, in units of the band's spread.
        Colour sp = flow.paletteSpread(lat);
        d[10] = std::clamp((lum(col[0], col[1], col[2]) - lum(c.x, c.y, c.z)) / std::max(lum(sp.x, sp.y, sp.z), 0.01f),
                           -3.0f, 3.0f);
        d[11] = -1;   // upper-cloud opacity: the first step derives it from the colour
    }
    return data;
}

Sim::Sim(Device &device, const SimParams &params) : device_(device), params_(params)
{
    prepare(params_);
    flow_.init(params_.flow);
    jet_ = std::make_unique<Buffer>(device_, flow_.jetTable().size() * sizeof(float));
    palette_ = std::make_unique<Buffer>(device_, flow_.paletteTable().size() * sizeof(float));
    flow_block_ = std::make_unique<Buffer>(device_, sizeof(FlowUBO));
    particles_ = std::make_unique<Buffer>(device_, size_t(params_.particles) * 12 * sizeof(float));
    vortex_vel_ = std::make_unique<Buffer>(device_, size_t(kMaxVortices) * 4 * sizeof(float));
    if (params_.solver)
        solver_ = std::make_unique<Solver>(device_, params_.solverParams);
    blank_solver_ = std::make_unique<Cube>(device_, 1, Format::RGBA32F);
    blank_ = std::make_unique<Cube>(device_, 1, Format::RGBA32F);
    jet_->upload(flow_.jetTable());
    palette_->upload(flow_.paletteTable());
    upload_flow();
    particles_->upload(seed_particles(flow_, params_));

    Kernel::Layout a;
    a.sampled = 3;        // solver, surface, height
    a.read_buffers = 3;   // jet, palette, flow block
    a.buffers = 1;        // particles
    a.uniforms = 1;
    a.threads_x = 256;
    a.threads_y = 1;
    advect_ = std::make_unique<Kernel>(device_, "advect", a);
    Kernel::Layout v;
    v.sampled = 1;
    v.read_buffers = 3;
    v.buffers = 1;
    v.threads_x = 64;
    v.threads_y = 1;
    vortex_kernel_ = std::make_unique<Kernel>(device_, "vortexvel", v);
}

Sim::~Sim() = default;

void Sim::upload_flow()
{
    FlowUBO ubo;
    std::memset(&ubo, 0, sizeof ubo);
    flow_.pack(ubo);
    flow_block_->upload(&ubo, sizeof ubo);
}

void Sim::build_surface()
{
    if (!surface_)
        surface_ = std::make_unique<Surface>(device_, params_.faceRes * params_.supersample);
    SurfaceParams sp;
    sp.particles = params_.particles;
    sp.softness = params_.softness;
    sp.aniso = params_.aniso;
    sp.maxAspect = params_.maxAspect;
    sp.jfaStart = params_.jfaStart;
    surface_->build(*particles_, sp);
    have_surface_ = true;
}

void Sim::request_vortex_velocities()
{
    const int n = int(flow_.vortices().size());
    if (n == 0)
        return;
    Bindings b;
    b.sampled = {{&solver_cube(), Filter::Linear}};
    b.read_buffers = {jet_.get(), palette_.get(), flow_block_.get()};
    b.buffers = {vortex_vel_.get()};
    vortex_kernel_->run_items(b, size_t(n));
    vortex_vel_read_ = vortex_vel_->read<float>();
    vortex_gens_ = flow_.vortexGens();
    vortex_pending_ = true;
}

void Sim::step(int substeps)
{
    if (vortex_pending_) {
        flow_.setVortexVelocities(vortex_vel_read_.data(), vortex_gens_);
        vortex_pending_ = false;
    }
    const SimParams &p = params_;
    const bool have = have_surface_;
    const int surface_texels = surface_ ? surface_->size() : params_.faceRes * params_.supersample;
    AdvectUniforms u{};
    u.life[0] = p.lifeMin;
    u.life[1] = p.lifeMax;
    u.count = p.particles;
    u.dt = p.dt;
    u.relax = 1.0f / p.relaxTime;
    u.recover = 1.0f / p.recoverTime;
    u.have_surface = have ? 1 : 0;
    u.diffuse = p.diffuseTime > 0 ? 1.0f / p.diffuseTime : 0.0f;
    // One mip above the particle spacing: the colour averaged over a few neighbours.
    const float spacingTexels = std::sqrt(4 * kPi / float(p.particles)) * float(surface_texels) / 2;
    u.diffuse_lod = std::log2(std::max(1.0f, spacingTexels)) + 1.0f;
    u.aniso = p.aniso ? 1 : 0;
    u.r0 = std::sqrt(4 * kPi / float(p.particles));
    u.shape_relax = p.shapeRelax;
    u.max_aspect = p.maxAspect;
    u.event_amp = p.eventAmp;
    u.event_grid = p.eventGrid;
    u.event_rate = p.eventRate;
    u.event_size = p.eventSize;
    u.event_bright = p.eventBright;
    u.segregate = p.segregate;
    u.decks = p.decks ? 1 : 0;
    u.cloud_gain = p.cloudGain;
    u.deck_depth = p.deckDepth;
    u.cloud_thick = p.cloudThick;
    u.day_night = p.dayNight;
    u.hot_x = std::cos(p.hotEastDeg * kPi / 180);
    u.hot_z = -std::sin(p.hotEastDeg * kPi / 180);   // east of +X is -Z
    std::copy(p.dayColour, p.dayColour + 4, u.day_colour), std::copy(p.nightColour, p.nightColour + 4, u.night_colour);
    u.cloud_diffuse = p.cloudDiffuseTime > 0 ? 1 / p.cloudDiffuseTime : 0.0f;

    Bindings b;
    b.sampled = {{&solver_cube(), Filter::Linear},
                 {have ? &surface_->colour() : blank_.get(), Filter::Linear},
                 {have ? &surface_->height() : blank_.get(), Filter::Linear}};
    b.read_buffers = {jet_.get(), palette_.get(), flow_block_.get()};
    b.buffers = {particles_.get()};
    for (int s = 0; s < substeps; ++s) {
        flow_.advance(p.dt);
        upload_flow();
        if (solver_)
            solver_->step(p.dt, *jet_, *palette_, *flow_block_);
        u.frame = ++frame_;
        b.uniforms = {{&u, sizeof u}};
        advect_->run_items(b, size_t(p.particles));
    }
    request_vortex_velocities();
}

void Sim::finish()
{
    if (!surface_)
        throw GpuError("Sim::finish needs a surface (build_surface)");
    const SimParams &p = params_;
    const int N = surface_->size();
    if (!final_) {
        int levels = 1;
        while ((1 << levels) <= N)
            ++levels;
        blurred_ = std::make_unique<Cube>(device_, N, Format::RGBA8, levels);
        final_ = std::make_unique<Cube>(device_, N, Format::RGBA8, levels);
        relief_ = std::make_unique<Cube>(device_, N, Format::R32F);
        normal_ = std::make_unique<Cube>(device_, N, Format::RGBA32F);
        Kernel::Layout bl;
        bl.sampled = 1;
        bl.written = 1;
        bl.uniforms = 1;
        bl.threads_x = bl.threads_y = 16;
        blur_ = std::make_unique<Kernel>(device_, "blur", bl);
        Kernel::Layout vl = bl;
        vl.sampled = 2;
        veil_ = std::make_unique<Kernel>(device_, "veil", vl);
        Kernel::Layout rl = bl;
        rl.sampled = 2;
        rl.read_buffers = 3;
        rl.written = 2;
        relief_kernel_ = std::make_unique<Kernel>(device_, "relief", rl);
    }
    const float spacing = std::sqrt(4 * kPi / float(p.particles));   // radians
    const float spacingTexels = spacing * float(N) / 2;

    struct {
        float sigma;
    } bu{p.blur * float(p.supersample)};
    Bindings b;
    b.sampled = {{&surface_->colour(), Filter::Nearest}};
    b.written = {blurred_.get()};
    b.uniforms = {{&bu, sizeof bu}};
    blur_->run_faces(b);
    blurred_->generate_mips();

    const float texels = p.veilScale * float(N) * 2.0f / kPi;
    struct {
        float veil, scale, lod;
    } vu{p.veil, p.veilScale, std::max(2.0f, std::log2(std::max(1.0f, texels)))};
    Bindings v;
    v.sampled = {{blurred_.get(), Filter::Linear}, {blurred_.get(), Filter::Nearest}};
    v.written = {final_.get()};
    v.uniforms = {{&vu, sizeof vu}};
    veil_->run_faces(v);
    final_->generate_mips();

    // Relief: particle height (at about the cell scale) plus the geostrophic height.
    const float lod = std::log2(std::max(1.0f, spacingTexels));
    struct {
        float lod, eps, relief_km, geo_km, slope, cavity;
    } ru{lod, std::exp2(lod) * 2.0f / float(N), p.reliefKm, p.geo * geo_km_per_psi(p), p.exaggeration / p.radiusKm,
         p.cavity};
    Bindings r;
    r.sampled = {{&solver_cube(), Filter::Linear}, {&surface_->height(), Filter::Linear}};
    r.read_buffers = {jet_.get(), palette_.get(), flow_block_.get()};
    r.written = {normal_.get(), relief_.get()};
    r.uniforms = {{&ru, sizeof ru}};
    relief_kernel_->run_faces(r);
}

std::vector<float> Sim::read_particles() const { return particles_->read<float>(); }

}   // namespace ecumene::flow
