// Drawing a whole world from a seed (`ecumene draw`): physical keys only,
// in formation order, each draw conditioned on the earlier ones, so a world
// reads as a place that formed. Derivation (core/derive.hpp) turns the
// physical keys into the knobs at bake time. The population is for variety,
// stratified by class with equal weights, not exoplanet statistics
// (docs/superpowers/specs/2026-11-22-random-world-diversity-design.md).
#pragma once

#include <cstdint>
#include <string>

namespace ecumene {

enum class DrawClass { Airless, Icy, Dusty, Wet, Volcanic, Veiled, Midsize, Giant };

struct Drawn {
    DrawClass cls;
    std::string text;   // a world file
};

Drawn draw_world(uint32_t seed);
const char *class_name(DrawClass cls);

}   // namespace ecumene
