#include "flow/surface.hpp"

#include <algorithm>
#include <cmath>

namespace ecumene::flow {

namespace {
constexpr float kPi = 3.14159265358979f;

int levels_for(int size)
{
    int l = 1;
    while ((1 << l) <= size)
        ++l;
    return l;
}

int next_pow2(int v)
{
    int p = 1;
    while (p < v)
        p <<= 1;
    return p;
}

Kernel::Layout layout(int read_buffers, int written, int buffers, int tx, int ty)
{
    Kernel::Layout l;
    l.read_buffers = read_buffers;
    l.written = written;
    l.buffers = buffers;
    l.uniforms = 1;
    l.threads_x = tx;
    l.threads_y = ty;
    return l;
}
}   // namespace

Surface::Surface(Device &device, int size) : device_(device), size_(size)
{
    const std::size_t texels = std::size_t(6) * std::size_t(size) * std::size_t(size);
    for (auto &b : ids_)
        b = std::make_unique<Buffer>(device_, texels * 4);
    colour_ = std::make_unique<Cube>(device_, size, Format::RGBA8, levels_for(size));
    height_ = std::make_unique<Cube>(device_, size, Format::R16F, levels_for(size));
    fill_ = std::make_unique<Kernel>(device_, "fill", layout(0, 0, 1, 256, 1));
    seed_ = std::make_unique<Kernel>(device_, "seed", layout(1, 0, 1, 256, 1));
    jfa_ = std::make_unique<Kernel>(device_, "jfa", layout(2, 0, 1, 16, 16));
    shade_ = std::make_unique<Kernel>(device_, "shade", layout(2, 2, 0, 16, 16));
}

Surface::~Surface() = default;

void Surface::build(const Buffer &particles, const SurfaceParams &p)
{
    const int N = size_;
    const float spacing = std::sqrt(4 * kPi / float(p.particles));   // radians
    // At a face centre. Equi-angular texels are 4/pi times wider there than a
    // plain cube map's, so the same face size gives a slightly coarser flood
    // start than fluid_advect's; the reach below has room to spare.
    const float spacingTexels = spacing * float(N) / 2;
    const std::size_t texels = std::size_t(6) * std::size_t(N) * std::size_t(N);

    struct {
        uint32_t value;
    } zero{0};
    Bindings fb;
    fb.buffers = {ids_[0].get()};
    fb.uniforms = {{&zero, sizeof zero}};
    fill_->run_items(fb, texels);

    struct {
        int32_t n;
    } su{N};
    Bindings sb;
    sb.read_buffers = {&particles};
    sb.buffers = {ids_[0].get()};
    sb.uniforms = {{&su, sizeof su}};
    seed_->run_items(sb, std::size_t(p.particles));

    // Particles are near-uniform, so no cell is wider than a few spacings: the
    // flood can start there rather than at N/2. Stretched cells reach
    // sqrt(maxAspect) times further along their major axis.
    const float reach = 3 * spacingTexels * (p.aniso ? std::sqrt(p.maxAspect) : 1.0f);
    const int start = p.jfaStart > 0 ? p.jfaStart : std::min(N / 2, next_pow2(int(std::ceil(reach))));
    steps_.clear();
    for (int k = start; k >= 1; k /= 2)
        steps_.push_back(k);
    steps_.push_back(1);   // JFA+1 cleans up most of the remaining errors
    struct {
        int32_t n, step;
        float inv_r02;
        int32_t aniso;
    } ju{N, 0, 1 / (spacing * spacing), p.aniso ? 1 : 0};
    int src = 0;
    for (int k : steps_) {
        ju.step = k;
        Bindings jb;
        jb.read_buffers = {&particles, ids_[src].get()};
        jb.buffers = {ids_[1 - src].get()};
        jb.uniforms = {{&ju, sizeof ju}};
        jfa_->run_faces(jb, N);
        src = 1 - src;
    }
    final_ = src;

    struct {
        int32_t n, probe;
        float soft, inv_r02;
        int32_t aniso, mode;
    } hu{N, std::max(1, int(std::lround(0.5f * spacingTexels))), p.softness, 1 / (spacing * spacing),
         p.aniso ? 1 : 0, 0};
    Bindings hb;
    hb.read_buffers = {&particles, ids_[final_].get()};
    hb.written = {colour_.get(), height_.get()};
    hb.uniforms = {{&hu, sizeof hu}};
    shade_->run_faces(hb, N);
    colour_->generate_mips();
    height_->generate_mips();
}

std::vector<uint32_t> Surface::read_ids() const { return ids_[final_]->read<uint32_t>(); }

}   // namespace ecumene::flow
