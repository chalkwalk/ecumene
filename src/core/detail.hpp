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

constexpr int DETAIL_MATERIALS = 4;   // the ground's, as the mask weights them
constexpr int DETAIL_TILES = 5;       // and a cloud tile, for the cloud layer's edges and tops
extern const char *const DETAIL_NAMES[DETAIL_TILES];   // rock, soil, ice, plants, cloud

struct DetailTiles {
    int size = 0;          // texels a side; 0: none
    double tile_km = 0;    // the ground one tile spans at its coarsest use
    // Per material: albedo as a modulation, RGBA, linear: the base colour
    // times 2 x rgb (0.5 = no change, a tile's mean is 0.5), a: roughness
    // likewise. Normal: tangent space (+x along the tile's u, +y its v), xyz.
    // The cloud tile's albedo is a density, mean 0.5, that erodes the cover's edges.
    std::array<std::vector<float>, DETAIL_TILES> albedo, normal;
};

// The tiles for a world whose base maps have texels of base_texel_km. The
// tile spans a power of two km near 4 base texels; a renderer samples it at
// that scale and at 1/6, 1/36 and 1/216 of it (the models are self-similar
// enough over that range; 6, not 8, so the octaves' repeats don't line up),
// mipmapped, fading an octave only once its texels are far below a pixel.
DetailTiles make_detail_tiles(const World &world, double base_texel_km, int size = 512);

// Writes PREFIX + "detail" SEP MATERIAL SEP {"albedo", "normal"} ".png" (albedo
// RGBA, normal RGB as 0.5 + 0.5 n, both linear 8-bit), adding each to files.
void write_detail_tiles(const DetailTiles &tiles, const std::string &prefix, const std::string &sep,
                        std::vector<std::string> &files);

}   // namespace ecumene
