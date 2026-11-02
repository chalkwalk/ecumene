// The Voronoi surface: each texel takes the colour and cloud-top height of the
// particle whose cell it lies in (cells stretched with the particles' ellipses),
// blended softly across cell edges. Seed, jump flood, shade: lifted from
// fluid_advect's Planet::buildSurface (6f601ac), on Ecumene's equi-angular
// grid. The band limit (blur) and the haze (veil) come later.
#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "core/gpu.hpp"

namespace ecumene::flow {

struct SurfaceParams {
    int particles = 0;
    float softness = 0.5f;   // edge blending, in units of the particle spacing
    bool aniso = true;
    float maxAspect = 6.0f;
    int jfaStart = 0;        // 0: picked from the particle spacing
};

class Surface {
  public:
    // A surface of face size `size`.
    Surface(Device &device, int size);
    ~Surface();

    // Builds colour (RGBA8, with mips) and height (R16F, with mips) from
    // `particles` (shaders/particles.glsl's layout).
    void build(const Buffer &particles, const SurfaceParams &p);

    int size() const { return size_; }
    const Cube &colour() const { return *colour_; }
    const Cube &height() const { return *height_; }
    // The final id grid: particle index + 1 per texel, 0 where none reached.
    std::vector<uint32_t> read_ids() const;
    // The jump-flood steps of the last build.
    const std::vector<int> &steps() const { return steps_; }

  private:
    Device &device_;
    int size_;
    std::unique_ptr<Buffer> ids_[2];
    int final_ = 0;
    std::unique_ptr<Cube> colour_, height_;
    std::unique_ptr<Kernel> fill_, seed_, jfa_, shade_;
    std::vector<int> steps_;
};

}   // namespace ecumene::flow
