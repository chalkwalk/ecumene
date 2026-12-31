#pragma once
// Kinematic, divergence-free flow on the unit sphere.
//
// Lifted from fluid_advect (src/flow_model.*, commit 6f601ac) with as few
// changes as possible, so it can be checked against it value for value
// (tests/test_flow.cpp): the reference-image path is left out (fence #4;
// generated planets never used it), Vec3 is Colour, and it lives in a
// namespace. Style kept from there, not Ecumene's.
//
// The velocity is u(p) = p x grad(psi)(p) for a scalar stream function psi
// defined on the sphere, so it is tangent and exactly divergence-free whatever
// psi is.  psi is a sum of:
//   * zonal jets:   psi_j(latitude), given as a table of the eastward speed U(lat)
//   * jet waves:    E(lat - lat_k) cos(m lon + phase), meanders riding on each jet
//   * vortices:     Gamma exp(-Q), Q an elliptical (east/north) quadratic form
//   * turbulence:   simplex noise carried along (and sheared) by the jets, in
//                   short-lived layers that cross-fade into fresh ones
// Only grad(psi) is ever evaluated (analytically, on the GPU, see flow.glsl).
// This class owns the parameters and evolves them in time on the CPU: vortices
// move with the flow at their centre (evaluated on the GPU, minus their own
// contribution) and merge when they meet, wave phases propagate with a
// Rossby-like dispersion, small vortices are born and die.  It then packs everything into a std140 uniform block.

#include <cstdint>
#include <array>
#include <random>
#include <vector>

#include "core/random.hpp"

namespace ecumene::flow {

struct Colour {
  float x = 0, y = 0, z = 0;
};

struct FlowParams {
  uint32_t seed = 1;
  int bands = 12;              // jets at |lat| = (k + 1/2) * pi / bands
  float jetSpeed = 0.5f;       // peak eastward jet speed, radians per time unit
  float waveAmp = 1.0f;        // multiplier on jet meanders
  float noiseAmp = 0.5f;       // multiplier on turbulence
  // A planet described by numbers instead of an image. Stops are sorted by latitude, degrees.
  std::vector<std::array<float, 2>> jetStops;      // (lat, eastward m/s): replaces the jet profile
  std::vector<std::array<float, 4>> paletteStops;  // (lat, r, g, b): replaces the random band colours
  float bandSpread = 0.06f;    // colour variation within a band, as a fraction of its colour
  bool stormColourSet = false;
  float stormColour[3] = {0.8f, 0.47f, 0.33f};
  float ovalMix = 1.0f;        // ovals: from the local band colour (0) to white (1)
  float vortexSizeTail = 0.0f; // 0: all ovals of similar size; 1: a heavy tail of big ones and many small
  int storms = 1;              // large persistent vortices
  float stormLatDeg = -100.0f; // their latitude, degrees (below -90: a random light zone)
  int smallVortices = 70;      // short-lived ovals (about 40% of them in the polar caps)
  float vortexStrength = 1.0f; // multiplier on vortex speeds
  float turbPeriod = 1.0f;     // multiplier on the lifetime of turbulence layers
  bool interact = true;        // vortices move with the full flow and can merge
  float latSpring = 0.3f;      // 1/time: pull of a vortex back to its home latitude
  // Belt eddies: small short-lived vortices, mostly cyclonic, dense where the
  // turbulence amplitude is high (belts, polar caps), carried by the jets.
  float cycloneDark = 0.5f;    // how much darker than their surroundings cyclones are painted (0 = not at all)
  float eddyAmp = 0.5f;        // peak swirl speed, as a fraction of jetSpeed (0 = off)
  int eddyGrid = 12;           // eddy cells per cube-face edge
  float eddySize = 1.0f;       // multiplies the eddies' scale: coarser cells, the same speed
  float eddyRate = 0.7f;       // chance per cell per window, where turbulence is strongest
  // Barotropic solver (src/solver.*): replaces meanders, turbulence and eddies.
  bool solver = false;
  float intermittency = 0.0f;  // 0: forcing is even along a latitude; 1: outbreaks with calm between
  float eddySizeTail = 0.0f;   // as vortexSizeTail, for the belt eddies
  float planetOmega = 42.0f;   // rotation rate in model units (radians per time unit), for the Coriolis term
  // Storm population. stormSize < 0 keeps the historical half height of 0.06 to 0.085 rad.
  float stormSize = -1.0f;      // median half height, radians
  float stormSizeSpread = 0.0f; // log standard deviation of the size
  float stormAspect = 1.8f;     // long axis over short
  float stormLife = -1.0f;      // model time; storms form and die, then reappear elsewhere. < 0: for ever
  float stormColourSpread = 0.0f;  // brightness differences between storms, as a fraction
  float stormSpiral = 0.3f;     // contrast inside storms
  bool stormStir = false;       // eddies inside storms; false: a painted two-armed spiral, as fluid_advect had
  float ovalSize = 1.0f;        // multiplier on the small ovals' radii
  float polarCalm[2] = {0.0f, 0.0f};  // north, south. 1: no forcing or small vortices towards that pole
  // Other kinds of weather, each entry a tuple from the command line.
  struct WaveTrain { float lat, m, speed, chevron, width, drift; };  // degrees; speed in jet peaks
  std::vector<WaveTrain> waveTrains;
  struct Outbreak { float lat, size, drift; };      // a source that lags its jet: a head and a wake
  std::vector<Outbreak> outbreaks;
  struct DarkSpot { float lat, size, life; };       // a fading dark oval and a bright companion
  std::vector<DarkSpot> darkSpots;
  struct PolarRing { float hemisphere; int n; float lat, size; };  // cyclones round a pole
  std::vector<PolarRing> polarRings;
};

enum VortexKind { kSmall, kStorm, kOutbreak, kDarkSpot, kCompanion, kPolarRing };

constexpr int kMaxVortices = 96;
constexpr int kMaxWaves = 48;
constexpr int kMaxOctaves = 4;
constexpr int kMaxLayers = 2 * kMaxOctaves;  // two cross-fading layers per octave
constexpr int kLutSize = 1024;  // latitude samples over [-pi/2, pi/2]

// Mirrors `FlowUBO` in shaders/flow.glsl (std140).
struct VortexGPU {
  // centre (w: paint height), east (w: life of the eddies in a storm), north (w: their seed), (1/a^2, 1/b^2, Gamma, paint rate)
  float c[4], e[4], n[4], k[4];
};
struct FlowUBO {
  float noiseA[kMaxLayers][4];       // domain offset xyz, age of the layer
  float noiseB[kMaxLayers][4];       // freq, amplitude (cross-fade weight included)
  int32_t counts[4];                // vortices, waves, noise layers, lut size
  float misc[4];                    // time, eddy peak speed, eddy grid, eddy rate
  float mask[4];                    // multipliers: jets, waves, vortices, turbulence
  float solver[4];                  // x: 1 = the barotropic solver is on, y: intermittency
  float style[4];                   // x: north polar calm, y: storm spiral contrast, z: south polar calm, w: eddy size
  VortexGPU vort[kMaxVortices];
  float vortCol[kMaxVortices][4];   // paint colour, a = relax weight target
  float waveA[kMaxWaves][4];        // lat, 1/w^2, amplitude, m
  float waveB[kMaxWaves][4];        // phase
};

class FlowModel {
 public:
  void init(const FlowParams& p);
  void advance(float dt);
  void pack(FlowUBO& ubo) const;

  // Eastward speed (rad/time) at latitude, from the jet table.
  float jetU(float lat) const;
  // GPU table, 8 floats per latitude sample: U, angular speed Omega, dOmega/dlat,
  // F (the jets' stream function without its large-scale trend, -integral (U - Ubar) dlat),
  // turbulence amplitude A, dA/dlat, Ubar (U smoothed over ~12 degrees), background PV Q.
  const std::vector<float>& jetTable() const { return gpuJet_; }
  // Component multipliers (jets, waves, vortices, turbulence), 0 or 1.
  void setMask(int component, float v) { mask_[component] = v; }
  float mask(int component) const { return mask_[component]; }
  // Velocity at each vortex centre without the vortex's own contribution, as
  // xyz per vortex (stride 4), measured when the vortices had generations `gens`.
  void setVortexVelocities(const float* v, const std::vector<uint32_t>& gens);
  std::vector<uint32_t> vortexGens() const;
  int merges() const { return merges_; }
  // Band table, same latitude sampling as the jet table: kLutSize entries of
  // (mean colour, cloud-top height), then kLutSize entries of (colour spread, 0).
  const std::vector<float>& paletteTable() const { return palette_; }
  Colour palette(float lat) const;
  float bandHeight(float lat) const;
  Colour paletteSpread(float lat) const;

  struct Vortex {
    float lat, lon, lat0;
    float a, b;           // east-west and north-south e-folding radii (radians)
    float vmax, sign;     // peak speed, +1 clockwise seen from outside
    float age, life;      // life < 0: persistent
    float oscAmp, oscFreq, oscPhase;
    float drift;          // fraction of the local jet speed it moves with
    float paintRate;      // how strongly it recolours particles in its core
    float col[4];
    float height;         // cloud-top height it gives its core: domes for anticyclones
    bool storm;
    int kind;             // see VortexKind
    int parent;           // companions: the slot of the spot they ride on
    uint32_t gen;         // changes whenever the slot gets a new vortex
    bool hasVel;          // vel holds a measured (east, north) velocity
    float vel[2];
    float area0;          // storms: original a*b, caps growth by mergers
    float eddyLife;       // storms: how long an eddy inside lasts, about one turn of the core
  };
  const std::vector<Vortex>& vortices() const { return vort_; }
  float time() const { return time_; }
  const FlowParams& params() const { return p_; }

 private:
  struct Wave {
    float lat, width, amp, m, phase, omega, modFreq, modPhase;
    float chevron = 0;
  };
  void buildTables();
  void buildWaves();
  void spawnSmallVortex(Vortex& v, bool initial);
  void makeStorm(Vortex& v, bool initial);
  void makeDarkSpot(Vortex& v, float lat, float size, float life, bool initial);
  void mergeVortices();
  float jetShear(float lat) const;
  float randf(float a, float b) { return UniformFloat{a, b}(rng_); }

  FlowParams p_;
  std::mt19937 rng_;
  float time_ = 0;
  std::vector<float> jet_, palette_;
  std::vector<float> stormLats_;  // where storms form
  std::vector<float> shearLats_;  // latitudes of strongest shear (vortex homes)
  std::vector<Wave> waves_;
  std::vector<Vortex> vort_;
  std::vector<float> gpuJet_;
  float noiseFreq_[kMaxOctaves], noiseAmpl_[kMaxOctaves];
  int octaves_ = 2;
  float turbPeriod_ = 1;  // lifetime of one turbulence layer
  float mask_[4] = {1, 1, 1, 1};
  uint32_t nextGen_ = 1;
  int merges_ = 0;
};

}  // namespace ecumene::flow
