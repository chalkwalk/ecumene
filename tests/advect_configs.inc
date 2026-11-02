// Particle configurations shared by tests/test_advect.cpp and
// tools/advect_reference.cpp. S is fluid_advect's PlanetParams or Ecumene's
// SimParams (the field names are the same).
//   0: the scripted flow, defaults (anisotropic cells, one deck)
//   1: a generated planet's weather, round cells, short lives (respawning)
//   2: a generated planet's weather, vortices moved by the flow, two decks
// No surface yet (the Voronoi comes with the next step of the lift), so the
// paths that read it back are left for then.
#include "flow_configs.inc"

constexpr int ADVECT_CONFIGS = 3;
constexpr int ADVECT_PARTICLES = 1024;
constexpr int ADVECT_CALLS = 3;      // step() calls, each of ADVECT_SUBSTEPS
constexpr int ADVECT_SUBSTEPS = 10;

template <class S> void advect_config(S &s, int which)
{
    flow_config(s.flow, which == 0 ? 0 : 1);
    s.particles = ADVECT_PARTICLES;
    if (which == 1) {
        s.aniso = false;
        s.lifeMin = 0.05f;
        s.lifeMax = 0.3f;
    }
    if (which == 2) {
        s.flow.interact = true;
        s.decks = true;
    }
}
