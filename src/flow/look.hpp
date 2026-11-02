// What fluid_advect's PBR lab did to a gas giant's maps (tools/pbr_maps.py,
// 6f601ac), done here on the baked maps: albedo scaled to the cloud family's
// Bond albedo, a nearly blank planet stretched to a contrast floor, the Y wave
// of Venus, cirrus as a clouds map, and the strength of the normals and of the
// occlusion. The cirrus streaks and the Y wave's wisps use Ecumene's own fixed
// noise (pbr_maps.py used numpy's), so they look alike, not the same.
#pragma once

#include "core/bake.hpp"
#include "flow/giant.hpp"

namespace ecumene::flow {

// Albedo (linear), normal (tangent space, true scale) and occlusion (orm.r,
// the cavity term at full strength) of `b` are finished in place; with
// cirrus, b.clouds is filled.
void apply_look(BakedWorld &b, const GiantLook &look);

}   // namespace ecumene::flow
