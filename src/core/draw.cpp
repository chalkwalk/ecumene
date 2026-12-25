#include "core/draw.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/air.hpp"
#include "core/conditions.hpp"
#include "core/derive.hpp"
#include "core/star.hpp"

namespace ecumene {

namespace {

constexpr double PI = 3.14159265358979323846;
constexpr double G_PER_RHO_KM = 2.796e-4;   // surface gravity, m/s^2, per g/cm^3 per km of radius
constexpr double JUPITER_KM = 71492, JUPITER_G = 24.79;
constexpr double AIR_FROM_Q = 0.03, AIR_SPAN_Q = 0.08;   // escape index from which air is kept
constexpr double AIR_FORCED_Q = 0.06;                    // classes that need air redraw size below this

// SplitMix64: the same numbers on every machine.
class Rng {
  public:
    explicit Rng(uint64_t seed) : s_(seed ^ 0x6472617721ULL) {}
    uint64_t next()
    {
        uint64_t z = (s_ += 0x9e3779b97f4a7c15ULL);
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        return z ^ (z >> 31);
    }
    double uniform() { return double(next() >> 11) * (1.0 / 9007199254740992.0); }
    double uniform(double a, double b) { return a + (b - a) * uniform(); }
    double log_uniform(double a, double b) { return std::exp(uniform(std::log(a), std::log(b))); }
    bool chance(double p) { return uniform() < p; }
    double normal()
    {
        double u = 1 - uniform(), v = uniform();
        return std::sqrt(-2 * std::log(u)) * std::cos(2 * PI * v);
    }

  private:
    uint64_t s_;
};

double smooth01(double x)
{
    x = std::clamp(x, 0.0, 1.0);
    return x * x * (3 - 2 * x);
}

struct Body {
    double r = 0, rho = 0, g = 0, s = 1, bar = 0, water = 0, methane = 0, ammonia = 0, haze = 0, ice = -1, age = -1, tidal = 0, ring = 0;
    std::string gas;
};

}   // namespace

const char *class_name(DrawClass cls)
{
    switch (cls) {
    case DrawClass::Airless: return "airless";
    case DrawClass::Icy: return "icy";
    case DrawClass::Dusty: return "dusty";
    case DrawClass::Wet: return "wet";
    case DrawClass::Volcanic: return "volcanic";
    case DrawClass::Veiled: return "veiled";
    case DrawClass::Midsize: return "mid-size";
    case DrawClass::Giant: return "giant";
    }
    return "?";
}

Drawn draw_world(uint32_t seed)
{
    Rng rng(seed);
    // The star.
    const double st = rng.uniform();
    const char type = st < 0.40 ? 'M' : st < 0.65 ? 'K' : st < 0.85 ? 'G' : 'F';
    const int sub = int(std::round(rng.uniform(0, 9)));
    // The class.
    DrawClass cls = DrawClass(std::min(7, int(rng.uniform() * 8)));
    Body b;
    auto rocky_size = [&](double r0, double r1, double rho0, double rho1) {
        b.r = rng.log_uniform(r0, r1);
        b.rho = rng.uniform(rho0, rho1);
        b.g = G_PER_RHO_KM * b.rho * b.r;
    };
    auto gas = [&](double co2) { b.gas = rng.chance(co2) ? "co2" : "n2"; };
    // Air a class needs: redraw the size until the world could hold it.
    auto hold_air = [&](double r0, double r1, double rho0, double rho1) {
        for (int i = 0; i < 20 && escape_q(b.g, b.r, b.s) <= AIR_FORCED_Q; i++)
            rocky_size(r0, r1, rho0, rho1);
    };
    switch (cls) {
    case DrawClass::Airless:
        rocky_size(300, 4000, 2.5, 5.5);
        b.s = rng.log_uniform(0.02, 40);
        break;
    case DrawClass::Icy:
        rocky_size(200, 3000, 1.4, 2.4);
        b.s = rng.log_uniform(1e-4, 0.03);
        b.ice = rng.uniform(0.3, 0.9);
        if (rng.chance(0.6))   // a moon of a giant: tides, and over an ocean a cracked shell
            b.tidal = rng.uniform(0.05, 0.8);
        if (rng.chance(smooth01((escape_q(b.g, b.r, b.s) - AIR_FROM_Q) / AIR_SPAN_Q))) {
            b.bar = rng.log_uniform(1e-5, 2);
            gas(0.2);
            if (b.bar > 0.5 && rng.chance(0.5))
                b.haze = rng.log_uniform(0.5, 6);   // a Titan
        }
        break;
    case DrawClass::Dusty:
        rocky_size(1500, 7000, 3.5, 5.5);
        b.s = rng.log_uniform(0.15, 3);
        hold_air(1500, 7000, 3.5, 5.5);
        b.bar = rng.log_uniform(0.002, 0.3);
        if (rng.chance(0.5))
            b.water = rng.log_uniform(0.001, 0.08);
        gas(0.7);
        break;
    case DrawClass::Wet: {
        rocky_size(4000, 9000, 4.5, 6);
        b.bar = rng.log_uniform(0.3, 4);
        b.water = rng.log_uniform(0.15, 8);
        gas(0.4);
        // The light that gives a temperate mean under this air.
        double want = rng.uniform(265, 320);
        // One in six formed far out, where ammonia froze in with the water: its
        // seas last in the cold, under air that lets it be. (Its own stream.)
        if (Rng cold(uint64_t(seed) ^ 0x6E6833ULL); cold.chance(1.0 / 6)) {   // "nh3"
            b.ammonia = cold.uniform(0.08, 0.33);
            want = brine_freezes_k(b.ammonia) + cold.uniform(3, 28);
            if (gas_of(b.gas).oxidises == 2)
                b.gas = "n2";
        }
        double lo = 1e-4, hi = 5000;
        for (int i = 0; i < 80; i++) {
            const double mid = std::sqrt(lo * hi);
            (mean_surface_k(mid, b.bar, gas_of(b.gas), b.g) < want ? lo : hi) = mid;
        }
        b.s = std::sqrt(lo * hi);
        hold_air(4000, 9000, 4.5, 6);
        break;
    }
    case DrawClass::Volcanic:
        if (rng.chance(0.5)) {   // a tidally heated moon
            rocky_size(1000, 3000, 2.8, 3.8);
            b.s = rng.log_uniform(0.005, 0.1);
            b.tidal = rng.uniform(0.6, 1.6);
        } else {   // young and hot
            rocky_size(4000, 8000, 4.5, 6);
            b.age = rng.log_uniform(0.03, 0.8);
            b.s = rng.log_uniform(0.5, 2000);
        }
        if (rng.chance(smooth01((escape_q(b.g, b.r, b.s) - AIR_FROM_Q) / AIR_SPAN_Q))) {
            b.bar = rng.log_uniform(1e-4, 0.05);
            b.gas = "so2";
        }
        break;
    case DrawClass::Veiled:
        rocky_size(2500, 9000, 1.8, 5.5);
        b.s = rng.log_uniform(0.005, 3);
        hold_air(2500, 9000, 1.8, 5.5);
        b.bar = rng.log_uniform(5, 150);
        if (rng.chance(1.0 / 3))   // a Titan, all orange veil; the rest show a deck
            b.haze = rng.log_uniform(0.5, 6);
        gas(0.5);
        // Air that kept its nitrogen in no more light than Earth's kept water
        // more often than not: seas, ice or cloud under it. (Its own stream.)
        if (Rng wet(uint64_t(seed) ^ 0x7761746572ULL); b.gas == "n2" && b.haze == 0 && b.s < 1 && wet.chance(0.7))   // "water"
            b.water = wet.log_uniform(0.02, 4);
        break;
    case DrawClass::Midsize: {
        // Between Earth and Neptune: a rock core of 2 to 20 Earths, and the
        // hydrogen it kept. Strong light strips it, a lighter world's sooner
        // (the radius valley, near 1.8 Earth radii: Fulton et al. 2017); what is
        // left swells it by Lopez and Fortney (2014), their equation 3.
        const double mass = rng.log_uniform(2, 20);
        b.s = rng.log_uniform(0.05, 1000);
        b.age = rng.uniform(0.5, 10);
        const bool stripped = rng.chance(smooth01(0.5 + std::log10(b.s / (20 * std::pow(mass / 5, 1.5))) / 1.5));
        const double share = rng.log_uniform(0.002, 0.1);   // of its mass, hydrogen and helium
        double r = std::pow(mass, 0.27);
        if (!stripped)
            r += 2.06 * std::pow(mass, -0.21) * std::pow(share / 0.05, 0.59) * std::pow(b.s, 0.044) * std::pow(b.age / 5, -0.18);
        b.r = r * 6371;
        b.g = 9.81 * mass / (r * r);
        if (stripped) {   // the air it breathed out since, and perhaps deep seas
            b.bar = rng.log_uniform(0.3, 60);
            gas(0.5);
            if (rng.chance(0.6))
                b.water = rng.log_uniform(0.3, 40);
        } else {
            b.bar = rng.log_uniform(5, 100);
            b.gas = "h2";
        }
        if (rng.chance(0.15))
            b.ring = rng.log_uniform(0.03, 1.5);
        break;
    }
    case DrawClass::Giant: {
        const double mass = rng.log_uniform(0.03, 8);
        b.s = rng.log_uniform(1e-4, 3000);
        b.r = JUPITER_KM * (0.35 + 0.65 * smooth01(std::log10(mass / 0.03) / 1.2)) *
              (1 + 0.3 * smooth01(std::log10(b.s / 30) / 2));
        b.g = JUPITER_G * mass * (JUPITER_KM / b.r) * (JUPITER_KM / b.r);
        // Rings: all four of ours have them, from ghosts to Saturn's. Not close
        // to the star, where even rock dust is soon lost.
        if (rng.chance(0.5 * (1 - smooth01(std::log10(b.s) / 2))))
            b.ring = rng.log_uniform(0.03, 2);
        break;
    }
    }
    if (b.age < 0)
        b.age = rng.uniform(0.5, 10);
    // Tidal locking, by the year the star and the light give.
    World orbit;
    orbit.texts["star.spectral_type"] = std::string(1, type) + std::to_string(sub);
    orbit.numbers["star.insolation"] = b.s;
    const double year = year_days(orbit);
    bool locked = rng.chance(lock_chance(year, cls == DrawClass::Giant));
    if (cls == DrawClass::Volcanic && b.tidal > 0)
        locked = false;   // locked to its giant, not to the star
    // Air no denser than its frost: what the coldest lasting place, a locked
    // world's night or the mean, can't keep up lies frozen on the ground.
    if (b.bar > 0 && b.gas != "h2" && cls != DrawClass::Giant) {
        const Gas &gas_ = gas_of(b.gas);
        // The ice sets the pressure, by its own temperature: less of it, nearer the
        // pole and colder. (Its own stream, so it moves no other draw.)
        Rng ice(uint64_t(seed) ^ 0x66726f7374ULL);   // "frost"
        const double share = std::exp(ice.uniform(-3.0, 0.0));
        for (int i = 0; i < 30; i++) {   // thinner air is colder air: down to a balance, or to none
            const double mean = mean_surface_k(b.s, b.bar, gas_, b.g);
            const double most = saturation_bar(gas_, locked ? locked_k(mean, b.bar, -1) : mean);
            if (b.bar <= most)
                break;
            b.bar = share * most;
        }
        if (b.bar < 1e-7) {
            b.bar = 0, b.haze = 0;
            if (cls == DrawClass::Dusty || cls == DrawClass::Veiled)
                cls = DrawClass::Airless;   // no air to carry dust, or to veil it
        }
    }
    const double rot = locked ? std::clamp(year * 24, 2.0, 6000.0)
                       : cls == DrawClass::Giant ? rng.uniform(8, 20)
                                                 : rng.log_uniform(8, 200);
    const double obliquity = rng.chance(0.9) ? std::min(180.0, std::abs(rng.normal() * 12)) : rng.uniform(0, 180);

    std::string t;
    char line[160];
    auto put = [&](const char *fmt, auto... v) {
        std::snprintf(line, sizeof line, fmt, v...);
        t += line;
    };
    // Methane seas where methane is liquid. The last draw, so it moves no other.
    if (const Gas &ch4 = gas_of("ch4"); cls != DrawClass::Giant && b.water <= 0 && b.bar > ch4.triple_bar) {
        const double t_k = mean_surface_k(b.s, b.bar, gas_of(b.gas), b.g);
        if (t_k > std::max(ch4.triple_k - 4, condenses_k(gas_of(b.gas), b.bar)) && t_k < std::min(condenses_k(ch4, b.bar), 113.0) &&
            rng.chance(0.6))
            b.methane = rng.log_uniform(0.02, 1.5);
    }
    // Its crust's iron: what its place gives, half to twice (how much sank to
    // the core and how much rusted into the mantle vary that much).
    double iron = 0;
    if (cls != DrawClass::Giant) {
        World place;
        place.numbers["star.insolation"] = b.s;
        iron = std::clamp(crust_iron(place) * std::exp(rng.uniform(-0.7, 0.7)), 0.5, 25.0);
    }
    put("look = 1\n# drawn: class %s, star %c%d (ecumene draw %u)\n", class_name(cls), type, sub, seed);
    put("seed = %u\nname = \"drawn_%u\"\n\n[star]\nspectral_type = \"%c%d\"\ninsolation = %.6g\n", seed, seed, type,
        sub, b.s);
    put("\n[body]\nradius_km = %.6g\ngravity = %.6g\nage_gyr = %.4g\nrotation_hours = %.5g\nobliquity_deg = %.4g\n",
        b.r, b.g, b.age, rot, obliquity);
    t += locked ? "tidally_locked = true\n" : "tidally_locked = false\n";
    if (b.tidal > 0)
        put("tidal_heating = %.4g\n", b.tidal);
    if (b.ring > 0)
        put("ring = %.3g\n", b.ring);
    if (cls != DrawClass::Giant) {
        put("\n[composition]\natmosphere_bar = %.6g\n", b.bar);
        if (b.bar > 0)
            put("atmosphere = \"%s\"\n", b.gas.c_str());
        if (b.water > 0)
            put("water = %.6g\n", b.water);
        if (b.ammonia > 0 && b.water > 0)
            put("ammonia = %.3g\n", b.ammonia);
        if (b.methane > 0)
            put("methane = %.4g\n", b.methane);
        if (b.haze > 0)
            put("haze = %.4g\n", b.haze);
        if (b.ice >= 0)
            put("ice = %.4g\n", b.ice);
        put("crust_iron = %.3g\n", iron);
    }
    return {cls, t};
}

}   // namespace ecumene
