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
