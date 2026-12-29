// A baked world as one binary glTF file (.glb): the planet as a mesh with its
// maps as glTF 2.0 materials, which engines and viewers open as it is. The
// ground is a sphere of radius 1; clouds and air are shells over it, a ring a
// disc round it (docs/conventions.md, "One file").
#pragma once

#include <cstdint>
#include <vector>

#include "core/bake.hpp"
#include "core/world.hpp"

namespace ecumene {

std::vector<uint8_t> make_glb(const World &world, const BakedWorld &baked);

}   // namespace ecumene
