// Turning a world file into its maps (DESIGN.md §1, §6). A world with
// `giant.*` keys is a gas giant, baked by the flow (src/flow/); one with
// `rock.*` keys, or a body and no `giant.*` keys, a rocky world (src/rock/);
// any other is the empty bake, smooth grey. Knobs a file leaves out are
// derived from its physical keys (core/derive.hpp); explicit keys win.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "core/gpu.hpp"
#include "core/world.hpp"
#include "flow/giant.hpp"
#include "flow/rings.hpp"

namespace ecumene::rock {
struct RockyDescription;   // rock/rocky.hpp, which includes this
struct History;            // rock/history.hpp
}

namespace ecumene {


// A world's maps, read back from the GPU: four floats a texel, face by face,
// row by row (as FaceImage::read). Linear values; encoding happens on output.
struct BakedWorld {
    int size = 0;
    std::vector<float> albedo, normal, height, orm;
    std::vector<float> clouds;      // optional: white high cloud, cover in alpha (empty: none)
    // optional: a smooth clear layer over the ground, glTF's clear coat and film: R its strength, G its
    // roughness, B how far a thin film colours its reflection, A the film's thickness, micrometres (empty: none)
    std::vector<float> coat;
    std::vector<float> detail;      // optional: detail tiles' mask 1: rock, soil, ice, grass (empty: none)
    std::vector<float> detail2;     // optional: detail tiles' mask 2: forest, water, clearcoat, how much of the rock lies in beds (empty: none)
    std::vector<float> state;       // optional (BakeOptions::state): the rock's kind as a colour, darker the older (RGB
                                    // written; A, the regolith, kept in memory). Empty: not asked for, or no history
    std::vector<float> emission;    // optional: glow, linear RGB (A unused), in units of a white
                                    // surface under the Sun at Earth (src/core/glow.hpp); empty: none
    flow::Ring ring;                // optional: a giant's ring (giant.rings = 1); size 0: none
    std::vector<float> direction;   // each texel's direction, for tests
    double height_min_m = 0, height_max_m = 0;
    // The sea's level, metres in `height`'s datum, and the share of the world
    // under it (0: no sea).
    double sea_level_m = 0, sea_share = 0;
    double emission_max = 0;        // the brightest emission channel (a PNG stores emission over it)
    std::string note;               // what the derivation chose, in a few words (for logs and sweeps)
    // The air over a rocky surface as a layer of its own (a veil, or a giant's
    // deck over a sub-Neptune): its maps, and how much of it is seen over the
    // surface, 1 - the surface's visibility. Null when the bake composed it
    // into the surface maps (BakeOptions::bake_down) or there is no air to see.
    std::shared_ptr<BakedWorld> air;
    double air_cover = 0;
};

struct BakeOptions {
    int particles = 0;   // a gas giant's particles; 0: auto, the same density at every size
    int warmup = 0;      // a gas giant's flow steps before baking; 0: the default (tests use fewer)
    // The vorticity solver's cells a face edge, a power of two from 32 to
    // 512; 0: the default, 256. Three quarters of a giant's bake time is the
    // solver at 256 (memory-bound on an iGPU): 128 halves a bake, for
    // previews and sweeps, at a coarser storm field.
    int solver_res = 0;
    // true: the air composed into the surface maps, one layer (as a renderer
    // without layers wants); false: the surface clean, the air its own layer.
    bool bake_down = false;
    // true: a rocky world whose history runs writes its rock state as a map
    // (NAME_state), for review.
    bool state = false;
    // Set: a rocky world's history is shared. Empty, the bake runs it and
    // fills this; filled (at the same size), the bake takes it as it is and
    // skips the 35 s of plates and rivers, so a sweep of the climate keeps one
    // terrain and redoes only what the climate touches. Its height is the
    // terrain as eroded under the climate that filled it.
    std::shared_ptr<rock::History> held_history;
};

BakedWorld bake_world(Device &device, const World &world, int size, const BakeOptions &options = {});

bool is_giant(const World &world);
bool is_rocky(const World &world);
// The gas giant a world describes: its `giant.*` keys, the body's size, day
// and gravity, and the seed; with derive, the knobs it leaves out from its
// physical keys first (false: the model's own defaults, as fluid_advect had).
flow::GiantDescription giant_description(const World &world, bool derive = true);
// The rocky world a world describes: the knobs derived from its physical
// keys, then its `rock.*` keys, the body's size and gravity, and the seed.
rock::RockyDescription rocky_description(const World &world);

}   // namespace ecumene
