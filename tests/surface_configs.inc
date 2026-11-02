// Surface configurations shared by tests/test_surface.cpp and
// tools/surface_reference.cpp: advect_configs.inc's 0 (anisotropic cells, one
// deck) and 2 (two decks, vortices moved by the flow), with more particles, a
// small surface, and the surface read back by the particles once built.
#include "advect_configs.inc"

constexpr int SURFACE_CONFIGS = 2;
constexpr int SURFACE_PARTICLES = 4096;
constexpr int SURFACE_FACE = 48, SURFACE_SUPERSAMPLE = 2;   // a 96-texel Voronoi grid

template <class S> void surface_config(S &s, int which)
{
    advect_config(s, which == 0 ? 0 : 2);
    s.particles = SURFACE_PARTICLES;
    s.faceRes = SURFACE_FACE;
    s.supersample = SURFACE_SUPERSAMPLE;
}
// The run: ADVECT_CALLS calls of ADVECT_SUBSTEPS, build the surface (written
// out), then ADVECT_CALLS more, building the surface before each (so the
// particles read it back), and the particles written out.

// With the barotropic solver (every generated planet uses it): advect config 1's
// weather, at a smaller solver grid, run for SOLVER_CALLS calls.
constexpr int SOLVER_RES = 128, SOLVER_CALLS = 10;

template <class S> void solver_config(S &s)
{
    advect_config(s, 1);
    s.particles = SURFACE_PARTICLES;
    s.lifeMin = 20.0f;   // long lives: compare where the same particles went
    s.lifeMax = 60.0f;
    s.solver = true;
    s.solverParams.res = SOLVER_RES;
}

// The finished maps (band limit, haze, relief, normals): surface configs 0 and
// 1, the second with the haze on. Slopes exaggerated 50 times: at true scale
// the normals tilt by ~1e-3, which is fluid_advect's storage step for them
// (n * 0.5 + 0.5 in half floats), so there would be nothing to compare.
template <class S> void finish_config(S &s, int which)
{
    surface_config(s, which);
    s.blur = 0.9f;
    s.veil = which == 1 ? 0.4f : 0.0f;
    s.exaggeration = 50.0f;
}
