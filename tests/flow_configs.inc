// Flow configurations shared by tests/test_flow.cpp and tools/flow_reference.cpp,
// so Ecumene's FlowModel and fluid_advect's get exactly the same parameters.
// P is either FlowParams (the field names are the same).
//   0: the scripted flow with its defaults: procedural jets and bands, meanders,
//      turbulence, belt eddies, a storm and small ovals
//   1: a generated planet's weather (fluid_advect planets/gen/r303 and kin),
//      without the solver: designed winds and palette, wave trains, dark spots,
//      outbreaks, polar rings, a storm population
constexpr int FLOW_CONFIGS = 2;
constexpr int FLOW_STEPS = 60;        // advance() calls before comparing
constexpr float FLOW_DT = 0.05f;
constexpr int FLOW_POINTS = 2000;

template <class P> void flow_config(P &p, int which)
{
    p = P{};
    p.interact = false;   // vortex motion from GPU feedback differs by design; not compared here
    if (which == 0) {
        p.seed = 7;
        return;
    }
    p.seed = 303;
    p.jetStops = {{-90, 0}, {-85.9f, 0}, {-79.9f, 220}, {-64.1f, -93}, {-46.6f, 211}, {-19.4f, 0},
                  {0, -195}, {19.4f, 0}, {45.8f, 245}, {63.3f, -107}, {90, 0}};
    p.paletteStops = {{-90, 0.60f, 0.76f, 0.82f}, {-45, 0.58f, 0.76f, 0.87f}, {0, 0.59f, 0.82f, 0.81f},
                      {45, 0.55f, 0.80f, 0.82f}, {90, 0.59f, 0.79f, 0.81f}};
    p.bandSpread = 0.0544f;
    p.intermittency = 0.5f;
    p.vortexSizeTail = 0.87f;
    p.eddySizeTail = 0.28f;
    p.eddySize = 2.29f;
    p.smallVortices = 40;
    p.ovalMix = 0.2f;
    p.storms = 2;
    p.stormSize = 0.14f;
    p.stormSizeSpread = 0.46f;
    p.stormAspect = 1.55f;
    p.stormColourSpread = 0.3f;
    p.stormSpiral = 0.44f;
    p.stormLife = 112;
    p.ovalSize = 1.38f;
    p.polarCalm[0] = 1;
    p.waveTrains = {{-79.9f, 7, 0.7f, 0, 4, 0}, {30, 12, 0.4f, 0.5f, 3, 0.3f}};
    p.darkSpots = {{-39.7f, 0.12f, 70}};
    p.outbreaks = {{22, 0.05f, 0.8f}};
    p.polarRings = {{1, 6, 82, 0.03f}};
}

// Query points: a fixed spiral over the sphere, so both sides use the same ones.
inline void flow_point(int i, float out[3])
{
    const double golden = 2.39996322972865332, z = 1 - 2 * (i + 0.5) / FLOW_POINTS, r = std::sqrt(1 - z * z);
    out[0] = float(r * std::cos(golden * i));
    out[1] = float(z);
    out[2] = float(r * std::sin(golden * i));
}
