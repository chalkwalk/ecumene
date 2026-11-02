// Every key a world file may hold, with its unit, range and effect
// (PRINCIPLES §4). This table is the one place they are defined:
// `ecumene params --markdown` writes docs/parameters.md from it.
#pragma once

#include <string>
#include <vector>

namespace ecumene {

enum class ParamKind { Number, Integer, Boolean, Text };

struct Param {
    const char *key;      // "body.radius_km"; top-level keys have no section
    ParamKind kind;
    const char *unit;     // "" for none
    double min, max;      // the range real and plausible worlds span (numbers only)
    const char *effect;   // what it does to the world
    bool in_use;          // false: accepted and checked, but no layer reads it yet
};

const std::vector<Param> &world_params();
const Param *find_param(const std::string &key);

// docs/parameters.md, as Markdown.
std::string params_markdown();

}   // namespace ecumene
