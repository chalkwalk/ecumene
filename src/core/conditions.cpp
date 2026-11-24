#include "core/conditions.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>

#include "core/bake.hpp"
#include "core/derive.hpp"
#include "core/star.hpp"

namespace ecumene {

namespace {

uint64_t mix(uint64_t z)
{
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

// SplitMix64: the same numbers on every machine.
class Stream {
  public:
    explicit Stream(uint64_t seed) : s_(mix(seed)) {}
    double uniform()
    {
        s_ += 0x9e3779b97f4a7c15ULL;
        return double(mix(s_) >> 11) * (1.0 / 9007199254740992.0);
    }
    double uniform(double a, double b) { return a + (b - a) * uniform(); }
    double normal()
    {
        const double u = 1 - uniform(), v = uniform();
        return std::sqrt(-2 * std::log(u)) * std::cos(2 * M_PI * v);
    }

  private:
    uint64_t s_;
};

}   // namespace

double lock_chance(char star_class, double insolation, bool giant)
{
    if (giant && insolation > 100)
        return 1;
    const char c = char(std::toupper(static_cast<unsigned char>(star_class)));
    if (c == 'M' && insolation > 0.2)
        return 0.8;
    if (c == 'K' && insolation > 0.5)
        return 0.3;
    return 0.03;
}

Spin spin(const World &world)
{
    Spin p;
    p.year_days = year_days(world);
    const auto type = world.texts.find("star.spectral_type");
    const char cls = type == world.texts.end() || type->second.empty() ? 'G' : type->second[0];
    const auto ins = world.numbers.find("star.insolation");
    // A giant's day: a giant's file, or a body mostly envelope whatever its
    // tables say (it is shaped as the giant with the same keys).
    const auto radius = world.numbers.find("body.radius_km");
    const bool giant = (is_giant(world) && !is_rocky(world)) ||
                       (radius != world.numbers.end() && envelope_share(radius->second) > 0.5);

    Stream rng(uint64_t(world.seed) ^ 0x7370696EULL);   // "spin"
    const double lock_draw = rng.uniform();
    const double day_draw = rng.uniform();
    const double tilt_pick = rng.uniform(), tilt_small = rng.normal(), tilt_any = rng.uniform(0, 180);

    if (auto it = world.flags.find("body.tidally_locked"); it != world.flags.end()) {
        p.locked = it->second;
        p.locked_set = true;
    } else {
        p.locked = lock_draw < lock_chance(cls, ins == world.numbers.end() ? 1.0 : ins->second, giant);
    }
    if (auto it = world.numbers.find("body.rotation_hours"); it != world.numbers.end()) {
        p.rotation_h = it->second;
        p.rotation_set = true;
    } else if (p.locked) {
        p.rotation_h = p.year_days * 24;
    } else if (giant) {
        p.rotation_h = 8 + 12 * day_draw;
    } else {
        p.rotation_h = std::exp(std::log(8.0) + (std::log(200.0) - std::log(8.0)) * day_draw);
    }
    if (auto it = world.numbers.find("body.obliquity_deg"); it != world.numbers.end()) {
        p.obliquity_deg = it->second;
        p.obliquity_set = true;
    } else if (p.locked) {
        p.obliquity_deg = 0;
    } else {
        p.obliquity_deg = tilt_pick < 0.9 ? std::min(180.0, std::abs(tilt_small * 12)) : tilt_any;
    }
    return p;
}

}   // namespace ecumene
