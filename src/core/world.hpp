// A world file (DESIGN.md §4): what a world is, and everything needed to make
// it again (PRINCIPLES §9).
#pragma once

#include <cstdint>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace ecumene {

constexpr int LOOK_VERSION = 1;

class WorldError : public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};

struct World {
    int look = LOOK_VERSION;
    uint32_t seed = 0;
    std::string name;
    std::string preset;
    std::map<std::string, double> numbers;      // every numeric key, by full key
    std::map<std::string, bool> flags;
    std::map<std::string, std::string> texts;
    std::vector<std::string> warnings;          // unknown keys, values out of range
};

// The seed of one part of it: `seeds.PART` ("terrain", "craters", "weather"), else the world's own.
uint32_t part_seed(const World &world, const char *part);

// Reads and checks a world file. Errors (unreadable, wrong types, a look this
// version can't render) throw WorldError; doubtful values become warnings.
World load_world(const std::string &path);
World parse_world(const std::string &toml_text, const std::string &default_name);

}   // namespace ecumene
