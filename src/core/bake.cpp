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

    FaceImage albedo(device, size), normal(device, size), height(device, size), orm(device, size),
        direction(device, size);
    FaceKernel empty(device, "empty", 5);
    const float params[4] = {EMPTY_GREY, EMPTY_GREY, EMPTY_GREY, 0.0f};
    empty.run({&albedo, &normal, &height, &orm, &direction}, params, sizeof params);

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
