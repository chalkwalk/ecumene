#include "core/bake.hpp"

#include <stdexcept>

namespace ecumene {

namespace {

// The grey of the empty world: the mean albedo of a dusty rock, linear.
constexpr float EMPTY_GREY = 0.25f;

}   // namespace

BakedWorld bake_world(Device &device, const World &, int size)
{
    if (size < 8 || size > 8192)
        throw std::invalid_argument("face size must be 8 to 8192 texels");

    Cube albedo(device, size, Format::RGBA32F), normal(device, size, Format::RGBA32F),
        height(device, size, Format::RGBA32F), orm(device, size, Format::RGBA32F),
        direction(device, size, Format::RGBA32F);
    Kernel::Layout layout;
    layout.written = 5;
    layout.uniforms = 1;
    Kernel empty(device, "empty", layout);
    const float params[4] = {EMPTY_GREY, EMPTY_GREY, EMPTY_GREY, 0.0f};
    Bindings b;
    b.written = {&albedo, &normal, &height, &orm, &direction};
    b.uniforms = {{params, sizeof params}};
    empty.run_faces(b);

    BakedWorld out;
    out.size = size;
    out.albedo = albedo.read();
    out.normal = normal.read();
    out.height = height.read();
    out.orm = orm.read();
    out.direction = direction.read();
    return out;
}

}   // namespace ecumene
