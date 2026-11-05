// Detail tiles (DESIGN.md §8, PRINCIPLES §8): small tileable maps, one per
// material, that continue a world's surface models below its base map's texel,
// for close range. The base bake writes a mask (BakedWorld::detail: rock, soil,
// ice, plants); these are the tiles it weights.
#pragma once

#include <array>
#include <string>
#include <vector>

#include "world.hpp"

namespace ecumene {

constexpr int DETAIL_MATERIALS = 4;
extern const char *const DETAIL_NAMES[DETAIL_MATERIALS];   // rock, soil, ice, plants

struct DetailTiles {
    int size = 0;          // texels a side; 0: none
    double tile_km = 0;    // the ground one tile spans at its coarsest use
    // Per material: albedo as a modulation, RGBA, linear: the base colour
    // times 2 x rgb (0.5 = no change, a tile's mean is 0.5), a: roughness
    // likewise. Normal: tangent space (+x along the tile's u, +y its v), xyz.
    std::array<std::vector<float>, DETAIL_MATERIALS> albedo, normal;
};

// The tiles for a world whose base maps have texels of base_texel_km. The
// tile spans a power of two km near 16 base texels; a renderer samples it at
// that scale and at 1/8 and 1/64 of it (the models are self-similar enough
// over that range), fading each out as its texels fall below a pixel.
DetailTiles make_detail_tiles(const World &world, double base_texel_km, int size = 512);

// Writes PREFIX + "detail" SEP MATERIAL SEP {"albedo", "normal"} ".png" (albedo
// RGBA, normal RGB as 0.5 + 0.5 n, both linear 8-bit), adding each to files.
void write_detail_tiles(const DetailTiles &tiles, const std::string &prefix, const std::string &sep,
                        std::vector<std::string> &files);

}   // namespace ecumene
