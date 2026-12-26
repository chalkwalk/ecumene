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

constexpr int DETAIL_MATERIALS = 6;   // rock, soil, ice, grass, forest, water (weighted by detail_mask + detail_mask2)
constexpr int DETAIL_TILES = 8;       // plus the cloud tile, for the cloud layer's edges and tops, and strata:
                                      // rock laid down in beds, detail_mask2's alpha of what detail_mask calls rock
extern const char *const DETAIL_NAMES[DETAIL_TILES];   // rock, soil, ice, grass, forest, water, cloud, strata

struct DetailTiles {
    int size = 0;          // texels a side; 0: none
    double tile_km = 0;    // the ground one tile spans at its coarsest use
    // Per material: albedo as a modulation, RGBA, linear: the base colour
    // times 2 x rgb (0.5 = no change, a tile's mean is 0.5), a: roughness
    // likewise. Normal: tangent space (+x along the tile's u, +y its v), xyz.
    // The cloud tile's albedo is a density, mean 0.5, that erodes the cover's edges.
    std::array<std::vector<float>, DETAIL_TILES> albedo, normal;
};

// The tiles for a world whose base maps have texels of base_texel_km. A
// renderer lays a tile over each cube face a few times at several repeat
// counts that share no period (2, 3, 4, 6, 9, 13, ... per face edge, x1.47 a
// step) and crossfades the two or three whose texels are near the pixel, so
// there is structure at every range and no one repeat dominates; the layers
// coarser than half a base texel are left to the base map. tile_km is the
// tile's span at Earth-like scale, for the slopes (the models are
// self-similar enough to reuse at every layer).
//
// Which tiles: the ground's materials, or a cloud deck's filaments and streaks
// (slots 0 and 1). The tiles must match the mask they are laid by, so a caller
// that writes the mask says which it wrote; Auto guesses from the world (a
// giant, or a rocky world whose ground hardly shows).
enum class DetailSurface { Auto, Ground, CloudTops };
DetailTiles make_detail_tiles(const World &world, double base_texel_km, int size = 1024,
                              DetailSurface surface = DetailSurface::Auto);

// Writes PREFIX + "detail" SEP MATERIAL SEP {"albedo", "normal"} ".png" (albedo
// RGBA, normal RGB as 0.5 + 0.5 n, both linear 8-bit), adding each to files.
void write_detail_tiles(const DetailTiles &tiles, const std::string &prefix, const std::string &sep,
                        std::vector<std::string> &files, int count = DETAIL_TILES);   // the first `count` of them

}   // namespace ecumene
