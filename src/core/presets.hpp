// Starting descriptions (DESIGN.md §11): `preset = "rocky.dusty"` in a world
// file reads one of these first, and every key of the file overrides it.
// Physical keys only: what shows on the world is derived, as for any other.
#pragma once

#include <string>
#include <vector>

namespace ecumene {

struct Preset {
    const char *name, *what, *text;   // its text is a world file's, without look, seed or name
};

const std::vector<Preset> &presets();
const Preset *find_preset(const std::string &name);

}   // namespace ecumene
