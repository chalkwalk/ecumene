// Turning a world file into its maps (DESIGN.md §1, §6). Today only the empty
// bake: every layer is still to come.
#pragma once

#include <vector>

#include "core/gpu.hpp"
#include "core/world.hpp"

namespace ecumene {

// A world's maps, read back from the GPU: four floats a texel, face by face,
// row by row (as FaceImage::read). Linear values; encoding happens on output.
struct BakedWorld {
    int size = 0;
    std::vector<float> albedo, normal, height, orm;
    std::vector<float> direction;   // each texel's direction, for tests
    double height_min_m = 0, height_max_m = 0;
};

BakedWorld bake_world(Device &device, const World &world, int size);

}   // namespace ecumene
