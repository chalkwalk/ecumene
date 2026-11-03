// A baked world as SNIS's pbr_lab takes a planet (--planet-maps PREFIX):
// PREFIX-albedoN.png, -normalN, -ormN, -cloudsN and -emissionN, N 0 to 5 in
// the game's face numbering (0 +z, 1 +x, 2 -z, 3 -x, 4 +y, 5 -y, as OpenGL
// cube faces), the planet's pole on the game's z axis (Ecumene's +y), normals
// in the game mesh's tangent frame (mesh.c's spherified cube), emission as
// the lab's materials hold it (colour, log10(nits) / 8 in alpha); and
// PREFIX-planet.txt, the planet's kind, its air for the lab's scattering,
// its cloud height, its ring and its size, one `key value` a line.
#pragma once

#include <string>
#include <vector>

#include "core/bake.hpp"
#include "core/cube.hpp"
#include "core/world.hpp"

namespace ecumene {

// The game's object frame from Ecumene's: Ecumene's north (+y) is the game's +z.
Vec3 snis_from_ecumene(const Vec3 &e);
Vec3 ecumene_from_snis(const Vec3 &g);

// Writes DIR/NAME-*.png and DIR/NAME-planet.txt, faces `size` texels a side.
// Returns the files written.
std::vector<std::string> write_snis(const World &world, const BakedWorld &baked, const std::string &dir, int size);

}   // namespace ecumene
