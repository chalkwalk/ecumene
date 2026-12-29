// The late history of a rocky world, after the craters (rocky_planet.py's
// shields, rift, valleys, calderas and lineae), on the CPU: a few hundred
// small stamps each, many following paths that read the height as they go,
// so serial by nature. They run on the fields read back from the GPU, at the
// bake's size, and go back up for the surface kernel.
#pragma once

#include <functional>
#include <vector>

#include "core/cube.hpp"
#include "rock/history.hpp"

namespace ecumene::rock {

// A world's fields, one texel after another (faces of n x n, rows from the
// top): height in km; marks (mare, fresh, dark, pit) and more (plume,
// lines, low, wobble), four floats a texel, as the GPU buffers hold them.
struct Fields {
    int n = 0;
    std::vector<float> height, marks, more;
};

struct Top {   // a volcano's summit and radius (radians), for its cloud plume
    Vec3 c;
    double a;
};

// Random numbers for one purpose (src/rock/rocky.cpp's streams).
struct StampRandom {
    std::function<double()> uniform;   // [0, 1)
    std::function<double()> normal;    // standard normal
};

// Each returns at once when its key is 0.
// The history's fractures at the bake's size: a graben a flat-floored trough,
// a thrust a lobate step, a fold a low ridge; worn by gardening (`degrade`, as
// the craters) and skipped where the ground is younger than the fracture.
void draw_fractures(Fields &f, double radius_km, const std::vector<Fracture> &fr,
                    const std::vector<float> &surface_myr, double degrade);
// Lava that ran from the volcanoes lately enough to show: `count` flows with
// ages spread evenly over `span_myr`, each from a flank down the ground as it
// lies, a thread where it is steep and a fan where it is gentle, until its
// lava is spent; later ones go round those before (about typical_km2, widely spread). Returns each texel's youngest
// flow's age, Myr (NO_FLOW: none); `rough` the ground's unevenness, km.
constexpr float NO_FLOW = 1e30f;
std::vector<float> lava_flows(std::vector<float> height, const std::vector<float> &rough, int n, double radius_km,
                              const std::vector<Vent> &vents, int count, double span_myr, double typical_km2,
                              StampRandom &rng);
// Where fissures open through a lid: near the volcanoes (by their activity), as
// the melt under them spreads, and through low ground, where the crust is thin.
// `anywhere`, 0..1: how far the lid is thin all over, on a hot world.
std::vector<Vent> fissure_vents(const std::vector<float> &height, int n, const std::vector<Vent> &volcanoes, int count,
                                double anywhere, StampRandom &rng);
// The flow over a direction, on lava_flows' grid of n a face: its age (or
// NO_FLOW), with the edge between two flows drawn smoothly through the grid.
float flow_at(const std::vector<float> &age, int n, const Vec3 &dir);
// The same as the eye has it from far off: how much of the ground there is
// covered, for a flow's margin is lobes and fingers too fine to draw. Some
// end crisply (thick and blocky), others thin out over a score of km (sheets):
// each flow has its own. `fine_km`: a texel of what is drawn.
struct FlowPart {
    float covered = 0;        // 0 to 1
    float age = NO_FLOW;      // the covered part's youngest flow's
    float others = NO_FLOW;   // the flow in the rest of it, if one is there
};
FlowPart flow_part(const std::vector<float> &age, int n, const Vec3 &dir, double radius_km, double fine_km);
void valleys(Fields &f, double strength, StampRandom &rng);
std::vector<Vent> calderas(Fields &f, int count, StampRandom &rng);   // returns them
// How far a crack in an ice shell stands open, 0..1, `way` along it: widest in
// the middle and shut at its tips (an ellipse, as a crack in an elastic sheet
// opens), or a wedge, hinged at its start and widest near its end.
double crack_open(double way, bool wedge);
void lineae(Fields &f, double radius_km, int count, StampRandom &rng);

}   // namespace ecumene::rock
