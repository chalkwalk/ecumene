// Export profiles (DESIGN.md §7): how one target wants a world's maps, as a
// small TOML file. A target's needs live in its profile, never in the model
// (PRINCIPLES §10). What it has no map for is folded into one it has.
#pragma once

#include <array>
#include <string>
#include <vector>

#include "core/bake.hpp"

namespace ecumene {

struct ExportProfile {
    std::string name;                     // empty: Ecumene's own conventions
    std::string files = "{world}_{map}_{face}";   // a map's file name, without its extension
    std::string layout = "faces";         // faces, equirect, cross (4 x 3, +Z in the middle) or all
    std::array<std::string, 6> faces = {"px", "nx", "py", "ny", "pz", "nz"};
    // Its maps, in Ecumene's names, and what the target calls each. Empty: all of them.
    std::vector<std::pair<std::string, std::string>> maps;
    bool normal_y_down = false;           // DirectX's green
    bool exr = false;
    bool detail_tiles = false;

    // The target's name for a map; empty: it takes no such map.
    std::string map_name(const std::string &map) const;
};

// Throws WorldError for an unreadable file, an unknown key or an impossible value.
ExportProfile load_profile(const std::string &path);
ExportProfile parse_profile(const std::string &toml_text, const std::string &default_name);

// The world with only the maps the profile takes: clouds it has no map for lie
// over the albedo (and hide the glow under them); heights are in the normals
// already. `left_out` gets what could be folded into nothing.
BakedWorld fold(BakedWorld world, const ExportProfile &profile, std::vector<std::string> &left_out);

}   // namespace ecumene
