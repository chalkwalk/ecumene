// Writing a baked world in the native layout (docs/conventions.md): each map's
// six faces, optionally an equirectangular view, and world.json.
#pragma once

#include <string>
#include <vector>

#include "core/bake.hpp"
#include "core/world.hpp"

namespace ecumene {

struct ExportProfile;   // core/profile.hpp

struct OutputOptions {
    std::string dir = ".";
    bool exr = true;         // linear half-float EXR beside each PNG
    bool equirect = true;    // NAME_MAP_equirect.png, 4 x 2 face sizes
    bool warped = false;     // faces as baked (equi-angular), not as a game's cube map samples them
    const ExportProfile *profile = nullptr;   // set: names, layout and maps as it says (exr, equirect and faces too)
    bool faces = true;       // false: no cube faces and no detail tiles (equirects only, for previews and frames)
};

// Returns the files written, in order.
std::vector<std::string> write_world(const World &world, const BakedWorld &baked, const OutputOptions &options);

// For tests and resampling: bilinear sample of a map (4 floats a texel) in a
// direction.
void sample_map(const std::vector<float> &map, int size, double x, double y, double z, float out[4]);

// A map as one wide picture, longitude -180 to 180 across, north at the top (4 floats a texel).
std::vector<float> equirect_of(const std::vector<float> &map, int size, int width, int height);

}   // namespace ecumene
