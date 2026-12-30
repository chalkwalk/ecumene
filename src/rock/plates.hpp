#pragma once

// Plates on the sphere, their crust, and the belts their boundaries raise,
// each active in its own window of the history's time.

#include <array>
#include <functional>
#include <cstdint>
#include <vector>

#include "rock/landscape.hpp"

namespace ecumene::rock {

struct Plate {
    Vec3 centre;           // the Voronoi seed, a unit vector
    Vec3 euler_pole;       // the rotation's axis, a unit vector
    double rate_rad_myr;   // about the pole; the sign turns it
    bool continental;
};

struct Belt {
    double start_myr, end_myr;   // when a boundary is active
};

struct Plates {
    std::vector<Plate> plate;
    std::vector<uint16_t> id;                         // each texel's plate
    std::vector<float> to_boundary_km;                // to the nearest boundary, along the grid
    std::vector<float> convergence_km_myr;            // there: closing speed (> 0) or opening (< 0)
    std::vector<uint16_t> boundary;                   // which boundary that is (an index into pairs)
    std::vector<std::array<uint16_t, 2>> pairs;       // each boundary's two plates, lower id first
    std::vector<float> land;                          // continental crust, 0 to 1 (its edge a 150 km ramp)
    std::vector<float> broad_land;       // land averaged over about 200 km: what kind of belt a boundary makes (empty: land's own)
    std::vector<uint32_t> across;                     // the texel across the nearest boundary
    std::vector<float> volcanic;                      // where an arc's volcanoes stand, 0 to 1: spots about 120 km apart
};

// A plate's surface velocity at unit direction p, km/Myr: its rotation about its pole.
Vec3 velocity(const Plate &q, const Vec3 &p, double radius_km);

// The rotation (row-major) value_fbm turns octave `octave`'s lattice by, drawn from the seed.
std::array<double, 9> lattice_turn(uint32_t seed, int octave);

// The unit-free tangent direction of steepest increase of f at texel t, fitted over its
// neighbours; `fallback` where the fit is degenerate or faces away from it.
Vec3 field_normal(const Grid &g, uint32_t t, const std::function<double(uint32_t)> &f, const Vec3 &fallback);

// Seeded value-noise fBm at unit directions, about -1 to 1: `octaves` octaves
// from `base_freq` (lattice cells per unit length) up, each twice as fine and `gain` as strong.
std::vector<float> value_fbm(const std::vector<Vec3> &dir, uint32_t seed, double base_freq, int octaves, double gain = 0.5);

// `land` averaged over about 200 km (Plates::broad_land).
std::vector<float> broad_land(const Grid &g, std::vector<float> land);

// Value noise on the sphere, seeded, about -1 to 1, with features about `scale_rad` across.
std::vector<float> warp_noise(const Grid &g, uint32_t seed, double scale_rad);

// Texels to the nearest (warped) plate centre; boundaries, distances, convergence.
Plates assign_plates(const Grid &g, std::vector<Plate> plates, double warp_rad, uint32_t seed);

// Plates given as a map: each texel's plate and its continental crust (0 to 1),
// for plates that no set of centres makes (tests: Earth's own). Their `centre`
// and `continental` are not read.
Plates plates_from(const Grid &g, std::vector<Plate> plates, std::vector<uint16_t> id, std::vector<float> land, uint32_t seed);

// 8 to 14 seeded plates carrying continental crust: a fractal field of its
// own, a share 0.42 s(continents / 0.8) of the sphere, whose coasts cross
// plates as Earth's do. At continents 0 there are no plates.
Plates make_plates(const Grid &g, uint32_t seed, double continents);

// One window a boundary, inside [0, span]: some ended long ago, a third still active at the end.
std::vector<Belt> belts(const Plates &p, uint32_t seed, double span_myr);

constexpr double OLD_FLOOR_MYR = 180;   // ocean floor older than this has gone down a trench

// Ocean crust's age, Myr: the straight distance within its own plate to the
// nearest texel on a boundary opening (convergence < 0) between two oceanic
// sides (land < 0.5), active at `t_myr` (start <= t <= end), over half that
// boundary's opening speed; at most OLD_FLOOR_MYR. Continental texels get the
// age the floor would have there, so a margin's ramp blends into the floor beside it.
std::vector<float> floor_age_myr(const Plates &p, const std::vector<Belt> &b, const Grid &g, double t_myr);

// An ocean floor's depth below the sea from its age, km (GDH1, Stein & Stein
// 1992): 2.6 + 0.365 sqrt(t) under 20 Myr, else 5.651 - 2.473 exp(-0.0278 t).
double floor_depth_km(double age_myr);

// The crust's standing height, km: +0.8 continental, -4.5 oceanic, scaled by
// s(continents / 0.8), with a 150 km ramp across continental edges. With
// `floor_age`, the oceanic level is -floor_depth_km(age), shifted so its
// mean over oceanic texels (land < 0.5) by area stays -4.5.
std::vector<float> crust_km(const Plates &p, const Grid &g, double continents,
                            const std::vector<float> *floor_age = nullptr);

// Uplift (km/Myr) at time t from the boundaries active then. Where ocean
// meets ocean head-on, one plate goes under and the other carries a
// volcanic arc behind the trench; its envelope goes to `arc` if given
// (unbroken, for bending; times `volcanic` it is the uplift), else it is
// broken into volcanoes here.
std::vector<float> uplift_km_myr(const Plates &p, const std::vector<Belt> &b, const Grid &g, double t_myr,
                                 std::vector<float> *arc = nullptr);

}   // namespace ecumene::rock
