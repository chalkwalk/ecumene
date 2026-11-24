#pragma once

#include "core/world.hpp"

namespace ecumene {

// How the world turns and goes round: from the file where it says, else drawn
// from the seed. The draws come in a fixed order (lock, day, tilt) whether or
// not each is set, so setting one key never changes another's draw.
struct Spin {
    double rotation_h = 24, obliquity_deg = 0, year_days = 365.25;
    bool locked = false;
    bool rotation_set = false, obliquity_set = false, locked_set = false;   // from the file, else drawn
};
Spin spin(const World &world);

// The chance a world is tidally locked to its star: close orbits of small
// stars; hot Jupiters always. star_class is the spectral type's letter.
double lock_chance(char star_class, double insolation, bool giant);

}   // namespace ecumene
