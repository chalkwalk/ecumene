#include "flow/flow_model.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ecumene::flow {

namespace {
constexpr float kPi = 3.14159265358979f;

float smoothstep(float e0, float e1, float x) {
  float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
  return t * t * (3 - 2 * t);
}
float lutLat(int i) { return -kPi / 2 + kPi * float(i) / float(kLutSize - 1); }
Colour mix(Colour a, Colour b, float t) { return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t}; }
Colour scale(Colour a, float s) { return {a.x * s, a.y * s, a.z * s}; }

uint64_t splitmix(uint64_t x) {
  x += 0x9E3779B97F4A7C15ull;
  x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
  x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
  return x ^ (x >> 31);
}
float hashUnit(uint64_t x) { return float(splitmix(x) >> 40) / float(1 << 24); }

// Unit position of (lat, lon); lon = atan2(x, z), Y is the pole.
void centre(float lat, float lon, float c[3]) {
  c[0] = std::cos(lat) * std::sin(lon);
  c[1] = std::sin(lat);
  c[2] = std::cos(lat) * std::cos(lon);
}
// Time the core of a Gaussian vortex takes to turn once: its rate is 2 Gamma / (a b).
float turnTime(const FlowModel::Vortex& v) { return 2 * kPi * 0.858f * v.a / (2 * std::max(v.vmax, 1e-3f)); }

float angleBetween(const FlowModel::Vortex& a, const FlowModel::Vortex& b) {
  float p[3], q[3];
  centre(a.lat, a.lon, p);
  centre(b.lat, b.lon, q);
  return std::acos(std::clamp(p[0] * q[0] + p[1] * q[1] + p[2] * q[2], -1.0f, 1.0f));
}
}  // namespace

void FlowModel::init(const FlowParams& p) {
  p_ = p;
  rng_.seed(p.seed);
  time_ = 0;
  buildTables();
  buildWaves();
  if (p_.solver) waves_.clear();  // it makes its own meanders
  for (const auto& t : p_.waveTrains) {
    Wave w{};
    w.lat = t.lat * kPi / 180;
    w.width = t.width * kPi / 180;
    w.m = t.m;
    w.amp = t.speed * p_.jetSpeed * std::cos(w.lat) / t.m;  // psi whose eastward swing is that speed
    w.modPhase = kPi / 2;                                   // no slow modulation: amp as given
    w.omega = t.m * t.drift * jetU(w.lat) / std::max(std::cos(w.lat), 0.05f);
    w.chevron = t.chevron;
    w.phase = randf(0, 2 * kPi);
    waves_.push_back(w);
  }

  vort_.clear();
  // Storms: big, persistent, at a strong shear latitude in the tropics/temperate band.
  std::vector<float> stormLats;
  for (float l : shearLats_) {
    Colour c = palette(l);
    if (std::fabs(l) > 0.25f && std::fabs(l) < 0.75f && bandHeight(l) > 0.2f) stormLats.push_back(l);
    (void)c;
  }
  if (stormLats.empty()) stormLats = shearLats_;
  // --storm-lat puts them at a given latitude, as anticyclones whatever the
  // shear table says there (to match a known planet); otherwise a random light zone.
  stormLats_ = stormLats;
  for (int i = 0; i < p_.storms && (p_.stormLatDeg >= -90.0f || !stormLats.empty()); ++i) {
    Vortex v{};
    makeStorm(v, true);
    vort_.push_back(v);
  }
  for (const auto& o : p_.outbreaks) {
    // Paints but hardly turns; it lags the jet, so what it paints trails away as a wake.
    Vortex v{};
    v.kind = kOutbreak;
    v.lat0 = v.lat = o.lat * kPi / 180;
    v.lon = randf(-kPi, kPi);
    v.b = o.size;
    v.a = o.size * 2.5f;
    v.vmax = 0.15f * p_.jetSpeed;
    v.sign = 1;
    v.life = -1;
    v.drift = o.drift;
    v.paintRate = 8.0f;
    Colour c = mix(palette(v.lat), Colour{0.98f, 0.97f, 0.94f}, 0.9f);
    v.col[0] = c.x; v.col[1] = c.y; v.col[2] = c.z;
    v.col[3] = 0.05f;  // keeps its colour for a long while, which sets the wake's length
    v.height = 1.0f;
    v.storm = true;
    v.gen = nextGen_++;
    vort_.push_back(v);
  }
  for (const auto& s : p_.darkSpots) {
    Vortex v{};
    makeDarkSpot(v, s.lat * kPi / 180, s.size, s.life, true);
    int parent = int(vort_.size());
    vort_.push_back(v);
    Vortex c{};  // the bright cloud that rides along its poleward edge
    c.kind = kCompanion;
    c.parent = parent;
    c.lat0 = c.lat = v.lat;
    c.lon = v.lon;
    c.a = v.a * 0.8f;
    c.b = v.b * 0.25f;
    c.sign = 1;
    c.life = v.life;
    c.age = v.age;
    c.paintRate = 6.0f;
    c.col[0] = 0.97f; c.col[1] = 0.98f; c.col[2] = 1.0f; c.col[3] = 0.5f;
    c.height = 1.0f;
    c.gen = nextGen_++;
    vort_.push_back(c);
  }
  for (const auto& r : p_.polarRings) {
    for (int i = 0; i < r.n + 1; ++i) {
      Vortex v{};
      v.kind = kPolarRing;
      bool centre = i == r.n;
      v.lat0 = v.lat = r.hemisphere * (centre ? 1.45f : r.lat * kPi / 180);
      v.lon = 2 * kPi * i / std::max(r.n, 1) + randf(-0.1f, 0.1f);
      v.b = r.size * randf(0.85f, 1.15f);
      v.a = v.b * randf(1.0f, 1.2f);
      v.vmax = 0.5f * p_.jetSpeed;
      v.sign = -r.hemisphere;  // cyclones
      v.life = -1;
      v.drift = 0;
      v.paintRate = 3.0f;
      Colour c = palette(v.lat);
      float k = randf(0.8f, 1.1f);
      v.col[0] = c.x * k; v.col[1] = c.y * k; v.col[2] = c.z * k;
      v.col[3] = 0.0f;
      v.height = 0.8f;
      v.storm = true;
      v.gen = nextGen_++;
      vort_.push_back(v);
    }
  }
  int nSmall = std::max(0, std::min(p_.smallVortices, kMaxVortices - int(vort_.size())));
  for (int i = 0; i < nSmall; ++i) {
    Vortex v{};
    spawnSmallVortex(v, true);
    vort_.push_back(v);
  }

  merges_ = 0;
  octaves_ = 2;
  const float freq[kMaxOctaves] = {7.0f, 17.0f, 31.0f, 53.0f};
  const float speed[kMaxOctaves] = {0.12f, 0.06f, 0.03f, 0.02f};
  for (int o = 0; o < kMaxOctaves; ++o) {
    noiseFreq_[o] = freq[o];
    // |grad noise| is roughly 2.5, so this gives a typical speed of speed[o] * jetSpeed.
    noiseAmpl_[o] = p_.noiseAmp * speed[o] * p_.jetSpeed / (freq[o] * 2.5f);
  }
}

void FlowModel::buildTables() {
  const float N = float(p_.bands);
  const float bandW = kPi / N;
  float r[8];
  for (float& x : r) x = randf(0, 2 * kPi);

  // Warped |latitude|: keeps the profile symmetric in structure but irregular in spacing.
  auto warped = [&](float lat) {
    float x = std::sqrt(lat * lat + 0.03f * 0.03f);
    return x + 0.12f * bandW * std::sin(5 * x + r[0]);
  };

  {
    jet_.resize(kLutSize);
    for (int i = 0; i < kLutSize; ++i) {
      float lat = lutLat(i);
      float xw = warped(lat);
      float amp = 1 + 0.25f * std::sin(3 * lat + r[1]) + 0.15f * std::sin(7 * lat + r[2]);
      float s = std::sin(N * xw);
      float u = amp * (s > 0 ? s : 0.55f * s);            // retrograde jets weaker
      u += 0.5f * std::exp(-std::pow(lat / (0.7f * bandW), 2.0f));  // equatorial super-rotation
      u *= smoothstep(1.5f, 1.25f, std::fabs(lat));      // calm towards the poles
      jet_[i] = p_.jetSpeed * u;
    }
  }
  if (!p_.jetStops.empty()) {  // measured or designed winds, smoothed over about 3 degrees
    std::vector<float> u(kLutSize);
    const auto& st = p_.jetStops;
    for (int i = 0; i < kLutSize; ++i) {
      float d = lutLat(i) * 180 / kPi;
      size_t k = 0;
      while (k + 2 < st.size() && st[k + 1][0] < d) ++k;
      float t = st.size() > 1 ? std::clamp((d - st[k][0]) / std::max(st[k + 1][0] - st[k][0], 1e-3f), 0.0f, 1.0f) : 0.0f;
      u[i] = st[k][1] + (st[std::min(k + 1, st.size() - 1)][1] - st[k][1]) * t * t * (3 - 2 * t);
    }
    float peak = 1e-6f;
    jet_.assign(kLutSize, 0.0f);
    for (int i = 0; i < kLutSize; ++i) {
      float s = 0;
      for (int k = -8; k <= 8; ++k) s += u[std::clamp(i + k, 0, kLutSize - 1)];
      jet_[i] = s / 17;
      peak = std::max(peak, std::fabs(jet_[i]));
    }
    for (float& x : jet_) x *= p_.jetSpeed / peak;
  }

  const float dLat = kPi / float(kLutSize - 1);
  auto deriv = [&](const std::vector<float>& f, int i) {
    int a = std::max(i - 1, 0), b = std::min(i + 1, kLutSize - 1);
    return (f[b] - f[a]) / (float(b - a) * dLat);
  };

  // Angular speed of the jets, which carries the turbulence layers around.
  std::vector<float> omega(kLutSize), turb(kLutSize);
  float maxShear = 0, maxDOmega = 0;
  for (int i = 0; i < kLutSize; ++i) omega[i] = jet_[i] / std::max(std::cos(lutLat(i)), 0.05f);
  for (int i = 0; i < kLutSize; ++i) {
    maxShear = std::max(maxShear, std::fabs(deriv(jet_, i)));
    if (std::fabs(lutLat(i)) < 1.2f) maxDOmega = std::max(maxDOmega, std::fabs(deriv(omega, i)));
  }
  // Layers live long enough to be sheared by about two radians across a unit
  // of latitude in the strongest shear, then fade into fresh ones.
  turbPeriod_ = p_.turbPeriod * 2.0f / std::max(maxDOmega, 1e-3f);

  // Turbulence amplitude: strongest in the cyclonic belts and the polar caps,
  // calmer in the anticyclonic zones.
  for (int i = 0; i < kLutSize; ++i) {
    float lat = lutLat(i);
    float cyc = smoothstep(0.0f, 0.4f * maxShear, -deriv(jet_, i) * (lat < 0 ? -1.0f : 1.0f));
    turb[i] = 0.5f + 1.0f * cyc + 2.0f * smoothstep(1.0f, 1.35f, std::fabs(lat));
  }
  for (int pass = 0; pass < 3; ++pass) {  // box blur, keeps dA/dlat modest
    std::vector<float> t = turb;
    for (int i = 0; i < kLutSize; ++i) {
      float s = 0;
      int n = 0;
      for (int k = -12; k <= 12; ++k) {
        int j = i + k;
        if (j >= 0 && j < kLutSize) s += t[j], ++n;
      }
      turb[i] = s / float(n);
    }
  }
  // Jets' stream function for the relief pass, without its large-scale trend:
  // F = -integral (U - Ubar) dlat, Ubar = U smoothed over about 12 degrees.
  std::vector<float> ubar(kLutSize);
  for (int i = 0; i < kLutSize; ++i) {
    float s = 0;
    for (int k = -34; k <= 34; ++k) s += jet_[std::clamp(i + k, 0, kLutSize - 1)];
    ubar[i] = s / 69.0f;
  }
  gpuJet_.assign(size_t(kLutSize) * 8, 0.0f);
  float F = 0;
  for (int i = 0; i < kLutSize; ++i) {
    if (i > 0) F -= 0.5f * (jet_[i] - ubar[i] + jet_[i - 1] - ubar[i - 1]) * dLat;
    gpuJet_[size_t(i) * 8 + 3] = F;
    gpuJet_[size_t(i) * 8 + 6] = ubar[i];
    float* g = &gpuJet_[size_t(i) * 8];
    g[0] = jet_[i];
    g[1] = omega[i];
    g[2] = deriv(omega, i);
    g[4] = turb[i];
    g[5] = deriv(turb, i);
  }

  // Background PV for the solver: Q = 2 Omega sin(lat) + the jets' vorticity,
  // -d(U cos)/dlat / cos. Smoothed over about 1.5 degrees: it is a second
  // derivative of a table that comes from image brightness.
  std::vector<float> zeta(kLutSize);
  for (int i = 0; i < kLutSize; ++i) {
    int a = std::max(i - 1, 0), b = std::min(i + 1, kLutSize - 1);
    float cu = (jet_[b] * std::cos(lutLat(b)) - jet_[a] * std::cos(lutLat(a))) / (float(b - a) * dLat);
    zeta[i] = -cu / std::max(std::cos(lutLat(i)), 0.05f);
  }
  for (int i = 0; i < kLutSize; ++i) {
    float s = 0;
    for (int k = -4; k <= 4; ++k) s += zeta[std::clamp(i + k, 0, kLutSize - 1)];
    gpuJet_[size_t(i) * 8 + 7] = 2 * p_.planetOmega * std::sin(lutLat(i)) + s / 9;
  }

  // Latitudes of strongest shear: local maxima of |dU/dlat|.
  shearLats_.clear();
  std::vector<float> dU(kLutSize, 0.0f);
  float maxd = 0;
  for (int i = 1; i < kLutSize - 1; ++i) {
    dU[i] = std::fabs(jet_[i + 1] - jet_[i - 1]);
    maxd = std::max(maxd, dU[i]);
  }
  for (int i = 2; i < kLutSize - 2; ++i)
    if (dU[i] >= dU[i - 1] && dU[i] > dU[i + 1] && dU[i] > 0.3f * maxd && std::fabs(lutLat(i)) < 1.1f)
      shearLats_.push_back(lutLat(i));

  {
    // Band colours: even bands are light zones, odd bands darker belts.
    const int maxBand = p_.bands + 2;
    std::vector<Colour> bandCol(2 * maxBand + 1);  // index: band * hemisphere sign + maxBand
    const Colour cream{0.93f, 0.89f, 0.80f}, ochre{0.90f, 0.76f, 0.52f};
    const Colour brown{0.60f, 0.42f, 0.30f}, red{0.70f, 0.38f, 0.24f}, greyb{0.56f, 0.49f, 0.43f};
    for (int k = -maxBand; k <= maxBand; ++k) {
      int band = std::abs(k);
      Colour c;
      if (band % 2 == 0) {
        c = mix(cream, ochre, band == 0 ? randf(0.4f, 0.7f) : randf(0.0f, 0.45f));
        c = scale(c, randf(0.93f, 1.0f));
      } else {
        c = randf(0, 1) < 0.5f ? mix(brown, red, randf(0, 1)) : mix(brown, greyb, randf(0, 1));
        c = scale(c, randf(0.85f, 1.05f));
      }
      float desat = std::min(0.6f, 0.07f * band);  // high latitudes are greyer
      float l = 0.3f * c.x + 0.55f * c.y + 0.15f * c.z;
      bandCol[k + maxBand] = mix(c, Colour{l, l, l * 1.03f}, desat);
    }
    std::vector<float> ripple(2 * maxBand + 1);
    for (float& x : ripple) x = randf(0, 2 * kPi);

    const Colour polar{0.47f, 0.47f, 0.50f};
    palette_.assign(size_t(kLutSize) * 24, 0.0f);
    for (int i = 0; i < kLutSize; ++i) {
      float lat = lutLat(i);
      float beta = N * warped(lat) / kPi + 0.5f;  // jets sit at integer beta
      int sgn = lat < 0 ? -1 : 1;
      Colour c{0, 0, 0};
      float wsum = 0;
      for (int j = int(std::floor(beta)) - 1; j <= int(std::floor(beta)) + 1; ++j) {
        if (j < 0 || j > maxBand) continue;
        float w = smoothstep(-0.12f, 0.12f, beta - j) - smoothstep(-0.12f, 0.12f, beta - j - 1);
        int idx = std::clamp(j * sgn, -maxBand, maxBand) + maxBand;
        float rip = 1 + 0.09f * std::sin(2 * kPi * (2 + idx % 3) * beta + ripple[idx]) +
                    0.04f * std::sin(2 * kPi * 7 * beta + 2 * ripple[idx]);
        c = {c.x + w * rip * bandCol[idx].x, c.y + w * rip * bandCol[idx].y, c.z + w * rip * bandCol[idx].z};
        wsum += w;
      }
      if (wsum > 0) c = scale(c, 1 / wsum);
      c = mix(c, polar, smoothstep(1.05f, 1.4f, std::fabs(lat)));
      if (!p_.paletteStops.empty()) {
        const auto& st = p_.paletteStops;
        float d = lat * 180 / kPi;
        size_t k = 0;
        while (k + 2 < st.size() && st[k + 1][0] < d) ++k;
        size_t n = std::min(k + 1, st.size() - 1);
        float t = n > k ? smoothstep(st[k][0], st[n][0], d) : 0.0f;
        c = mix({st[k][1], st[k][2], st[k][3]}, {st[n][1], st[n][2], st[n][3]}, t);
      }
      palette_[i * 4 + 0] = c.x;
      palette_[i * 4 + 1] = c.y;
      palette_[i * 4 + 2] = c.z;
    }

    for (int i = 0; i < kLutSize; ++i)  // synthetic colour spread: a few percent
      for (int k = 0; k < 3; ++k) palette_[size_t(kLutSize + i) * 4 + k] = p_.bandSpread * palette_[size_t(i) * 4 + k];
  }

  // Cloud-top height of the bands: bright zones are high (ammonia ice clouds),
  // dark belts deeper. Normalised luminance, kept in the palette's alpha.
  std::vector<float> lum(kLutSize);
  float lmean = 0, lsq = 0;
  int n = 0;
  for (int i = 0; i < kLutSize; ++i) {
    const float* c = &palette_[size_t(i) * 4];
    lum[i] = 0.3f * c[0] + 0.55f * c[1] + 0.15f * c[2];
    if (std::fabs(lutLat(i)) < 1.2f) lmean += lum[i], lsq += lum[i] * lum[i], ++n;
  }
  lmean /= n;
  float lstd = std::sqrt(std::max(lsq / n - lmean * lmean, 1e-6f));
  for (int i = 0; i < kLutSize; ++i)
    palette_[size_t(i) * 4 + 3] = std::clamp(0.5f * (lum[i] - lmean) / lstd, -1.5f, 1.5f);

  // Extreme colours (bright, dark) and the anomaly, in spreads, at which each
  // is reached: anomalies interpolate from the mean towards them, keeping the
  // brightness of mean + spread * anomaly but taking the reference's hues.
  // Without a reference they are mean +- 2.5 spreads (the same as before).
  for (int i = 0; i < kLutSize; ++i) {
    const float* m = &palette_[size_t(i) * 4];
    const float* sp = &palette_[size_t(kLutSize + i) * 4];
    for (int e = 0; e < 2; ++e) {
      float* q = &palette_[size_t((4 + e) * kLutSize + i) * 4];
      float sgn = e == 0 ? 1.0f : -1.0f;
      for (int k = 0; k < 3; ++k) q[k] = std::clamp(m[k] + sgn * 2.5f * sp[k], 0.0f, 1.0f);
      float lsp = std::max(0.3f * sp[0] + 0.55f * sp[1] + 0.15f * sp[2], 1e-3f);
      float dl = sgn * ((0.3f * q[0] + 0.55f * q[1] + 0.15f * q[2]) - (0.3f * m[0] + 0.55f * m[1] + 0.15f * m[2]));
      q[3] = std::max(dl / lsp, 0.5f);
    }
  }

  // Two cloud decks. What we see is an upper ammonia-ice deck of opacity alpha
  // over a deeper, coloured deck: colour = mix(lower, upper, alpha). Per
  // latitude the decks sit 2.5 colour spreads either side of the band's mean,
  // pulled a little towards the darkest belt and the brightest zone, so that
  // the band's mean colour and spread are kept: alpha_eq gives the mean
  // brightness, dAlpha the opacity change per unit of anomaly (one spread).
  int iz = 0, ib = 0;
  for (int i = 0; i < kLutSize; ++i)
    if (std::fabs(lutLat(i)) < 1.2f) {
      if (lum[i] > lum[iz] || std::fabs(lutLat(iz)) >= 1.2f) iz = i;
      if (lum[i] < lum[ib] || std::fabs(lutLat(ib)) >= 1.2f) ib = i;
    }
  auto L = [](const float* c) { return 0.3f * c[0] + 0.55f * c[1] + 0.15f * c[2]; };
  std::vector<float> zone(&palette_[size_t(iz) * 4], &palette_[size_t(iz) * 4] + 3);
  std::vector<float> belt(&palette_[size_t(ib) * 4], &palette_[size_t(ib) * 4] + 3);
  for (int i = 0; i < kLutSize; ++i) {
    const float* m = &palette_[size_t(i) * 4];
    const float* sp = &palette_[size_t(kLutSize + i) * 4];
    float* lo = &palette_[size_t(2 * kLutSize + i) * 4];
    float* up = &palette_[size_t(3 * kLutSize + i) * 4];
    for (int k = 0; k < 3; ++k) {
      lo[k] = std::clamp(0.8f * (m[k] - 2.5f * sp[k]) + 0.2f * std::min(belt[k], m[k]), 0.0f, 1.0f);
      up[k] = std::clamp(0.8f * (m[k] + 2.5f * sp[k]) + 0.2f * std::max(zone[k], m[k]), 0.0f, 1.0f);
    }
    float range = std::max(L(up) - L(lo), 1e-3f);
    lo[3] = std::clamp((L(m) - L(lo)) / range, 0.02f, 0.98f);  // alpha_eq
    up[3] = L(sp) / range;                                     // dAlpha per unit anomaly
  }
}

void FlowModel::buildWaves() {
  waves_.clear();
  const float bandW = kPi / float(p_.bands);
  // Jet cores: local extrema of U.
  for (int i = 1; i < kLutSize - 1 && int(waves_.size()) + 2 <= kMaxWaves; ++i) {
    float lat = lutLat(i);
    if (std::fabs(lat) > 1.2f) continue;
    bool ext = (jet_[i] > jet_[i - 1] && jet_[i] >= jet_[i + 1]) || (jet_[i] < jet_[i - 1] && jet_[i] <= jet_[i + 1]);
    if (!ext || std::fabs(jet_[i]) < 0.1f * p_.jetSpeed) continue;
    for (int w = 0; w < 2; ++w) {
      Wave wv{};
      wv.lat = lat;
      wv.width = 0.35f * bandW;
      wv.m = float(3 + rng_() % 12);
      float eps = randf(0.04f, 0.12f) * p_.waveAmp;
      float c = std::cos(lat);
      // Meridional speed of the meander ~ eps * |U_jet|.
      wv.amp = eps * std::fabs(jet_[i]) * c / wv.m;
      wv.phase = randf(0, 2 * kPi);
      // Rossby-like dispersion: phase speed U - B / K^2, so long waves lag the
      // jet more than short ones and the meander pattern keeps changing shape.
      float l = kPi / bandW;
      float K2 = wv.m * wv.m / (c * c) + l * l;
      float B = 0.6f * p_.jetSpeed * (16 + l * l);
      wv.omega = wv.m * (jet_[i] - B / K2) / c;
      wv.modFreq = randf(0.02f, 0.08f);
      wv.modPhase = randf(0, 2 * kPi);
      waves_.push_back(wv);
    }
  }
}

float FlowModel::jetU(float lat) const {
  float x = (lat / kPi + 0.5f) * float(kLutSize - 1);
  int i = std::clamp(int(std::floor(x)), 0, kLutSize - 2);
  float f = std::clamp(x - float(i), 0.0f, 1.0f);
  return jet_[i] + (jet_[i + 1] - jet_[i]) * f;
}

float FlowModel::jetShear(float lat) const { return jetU(lat + 0.005f) - jetU(lat - 0.005f); }

Colour FlowModel::paletteSpread(float lat) const {
  float x = (lat / kPi + 0.5f) * float(kLutSize - 1);
  size_t i = size_t(kLutSize + std::clamp(int(std::lround(x)), 0, kLutSize - 1)) * 4;
  return {palette_[i], palette_[i + 1], palette_[i + 2]};
}

float FlowModel::bandHeight(float lat) const {
  float x = (lat / kPi + 0.5f) * float(kLutSize - 1);
  return palette_[size_t(std::clamp(int(std::lround(x)), 0, kLutSize - 1)) * 4 + 3];
}

Colour FlowModel::palette(float lat) const {
  float x = (lat / kPi + 0.5f) * float(kLutSize - 1);
  int i = std::clamp(int(std::lround(x)), 0, kLutSize - 1);
  return {palette_[i * 4], palette_[i * 4 + 1], palette_[i * 4 + 2]};
}

void FlowModel::makeStorm(Vortex& v, bool initial) {
  const bool placed = p_.stormLatDeg >= -90.0f;
  v = Vortex{};
  v.kind = kStorm;
  v.lat0 = v.lat = placed ? p_.stormLatDeg * kPi / 180 : stormLats_[rng_() % stormLats_.size()];
  v.lon = randf(-kPi, kPi);
  if (p_.stormSize < 0) {
    v.b = randf(0.06f, 0.085f);
    v.a = v.b * randf(1.6f, 2.0f);
  } else {
    std::normal_distribution<float> gauss(0, 1);
    v.b = std::clamp(p_.stormSize * std::exp(p_.stormSizeSpread * gauss(rng_)), 0.012f, 0.3f);
    v.a = v.b * std::max(1.0f, p_.stormAspect * randf(0.85f, 1.15f));
  }
  v.vmax = p_.jetSpeed * randf(0.8f, 1.1f) * p_.vortexStrength;
  v.sign = placed ? (v.lat > 0 ? 1.0f : -1.0f) : jetShear(v.lat) > 0 ? 1.0f : -1.0f;
  v.life = p_.stormLife > 0 ? p_.stormLife * randf(0.6f, 1.4f) : -1;
  v.age = initial && v.life > 0 ? randf(0, v.life) : 0;
  v.oscAmp = 0.01f;
  v.oscFreq = randf(0.05f, 0.1f);
  v.oscPhase = randf(0, 6.28f);
  v.drift = 1.0f;
  v.paintRate = 3.0f;
  float tint = randf(0, 1);
  v.col[0] = 0.80f - 0.05f * tint; v.col[1] = 0.45f + 0.08f * tint; v.col[2] = 0.30f + 0.06f * tint;
  if (p_.stormColourSet) std::copy(p_.stormColour, p_.stormColour + 3, v.col);
  float k = 1 + p_.stormColourSpread * randf(-1, 1);
  for (int c = 0; c < 3; ++c) v.col[c] = std::min(1.0f, v.col[c] * k);
  v.col[3] = 0.0f;  // storm material does not relax back to the band colours
  v.height = 1.2f;  // the great storm is a high dome
  v.storm = true;
  v.gen = nextGen_++;
  v.area0 = v.a * v.b;
  v.eddyLife = turnTime(v);
}

void FlowModel::makeDarkSpot(Vortex& v, float lat, float size, float life, bool initial) {
  v = Vortex{};
  v.kind = kDarkSpot;
  v.lat0 = v.lat = lat;
  v.lon = randf(-kPi, kPi);
  v.b = size;
  v.a = size * randf(1.6f, 2.4f);
  v.vmax = 0.7f * p_.jetSpeed;
  v.sign = lat > 0 ? 1.0f : -1.0f;
  v.life = life * randf(0.7f, 1.3f);
  v.age = initial ? randf(0, 0.6f * v.life) : 0;
  v.drift = 0.9f;
  v.paintRate = 3.0f;
  std::copy(p_.stormColour, p_.stormColour + 3, v.col);
  v.col[3] = 0.0f;
  v.height = -0.4f;
  v.storm = true;
  v.gen = nextGen_++;
  v.eddyLife = turnTime(v);
}

void FlowModel::spawnSmallVortex(Vortex& v, bool initial) {
  v = Vortex{};
  if (shearLats_.empty()) return;
  for (int tries = 0; tries < 20; ++tries) {
    v.lat0 = v.lat = shearLats_[rng_() % shearLats_.size()] + randf(-0.02f, 0.02f);
    v.lon = randf(-kPi, kPi);
    bool clash = false;
    for (const Vortex& s : vort_)
      if (s.storm && std::fabs(s.lat - v.lat) < s.b * 2 &&
          std::fabs(std::remainder(s.lon - v.lon, 2 * kPi)) < s.a * 3)
        clash = true;
    if (!clash) break;
  }
  // High latitudes (as in Cassini and Juno images): many small, weak, mostly
  // cyclonic vortices, low in contrast under the polar haze.
  bool polar = randf(0, 1) < 0.4f * (1 - 0.5f * (p_.polarCalm[0] + p_.polarCalm[1]));
  if (polar) v.lat0 = v.lat = (randf(0, 1) * (2 - p_.polarCalm[0] - p_.polarCalm[1]) < 1 - p_.polarCalm[1] ? -1 : 1) * randf(0.85f, 1.4f);
  v.b = polar ? randf(0.01f, 0.022f) : randf(0.018f, 0.04f);
  // Real ovals range widely in size, with few big ones: a power law, by its inverse CDF.
  if (!polar && randf(0, 1) < p_.vortexSizeTail) v.b = 0.012f / std::pow(1.0f - 0.93f * randf(0, 1), 0.6f);
  v.b *= p_.ovalSize;
  v.a = v.b * (polar ? randf(1.0f, 1.2f) : randf(1.0f, 1.6f));
  v.vmax = p_.jetSpeed * (polar ? randf(0.15f, 0.3f) : randf(0.3f, 0.6f)) * p_.vortexStrength;
  // Clockwise seen from outside (+1) is anticyclonic in the north, cyclonic in the south.
  float cyclonic = v.lat > 0 ? -1.0f : 1.0f;
  if (polar) v.sign = randf(0, 1) < 0.85f ? cyclonic : -cyclonic;
  else v.sign = jetShear(v.lat) > 0 ? 1.0f : -1.0f;
  bool anticyclone = v.sign != cyclonic;
  v.life = randf(20, 60);
  v.age = initial ? randf(0, v.life) : 0;
  v.oscAmp = randf(0.0f, 0.01f);
  v.oscFreq = randf(0.1f, 0.3f);
  v.oscPhase = randf(0, 2 * kPi);
  v.drift = randf(0.8f, 1.0f);
  v.paintRate = polar ? 2.0f : 4.0f;
  Colour local = palette(v.lat);
  if (polar) {  // a shade darker (cyclones) or lighter than the surroundings
    float k = anticyclone ? 1.25f : 1 - 0.25f * p_.cycloneDark;
    v.col[0] = std::min(1.0f, local.x * k); v.col[1] = std::min(1.0f, local.y * k); v.col[2] = std::min(1.0f, local.z * k);
  } else if (anticyclone) {
    Colour o = mix(local, Colour{0.97f, 0.95f, 0.90f}, p_.ovalMix);  // white oval, or a pale one
    v.col[0] = o.x; v.col[1] = o.y; v.col[2] = o.z;
  } else {  // cyclones: a darker, browner patch
    const float d = p_.cycloneDark;
    v.col[0] = local.x * (1 - 0.15f * d); v.col[1] = local.y * (1 - 0.25f * d); v.col[2] = local.z * (1 - 0.3f * d);
  }
  v.col[3] = 0.25f;
  v.height = anticyclone ? (polar ? 0.4f : 0.7f) : -0.5f;
  v.storm = false;
  v.gen = nextGen_++;
  v.area0 = v.a * v.b;
}

std::vector<uint32_t> FlowModel::vortexGens() const {
  std::vector<uint32_t> g;
  for (const Vortex& v : vort_) g.push_back(v.gen);
  return g;
}

void FlowModel::setVortexVelocities(const float* vel, const std::vector<uint32_t>& gens) {
  for (size_t i = 0; i < vort_.size() && i < gens.size(); ++i) {
    Vortex& v = vort_[i];
    if (v.gen != gens[i]) continue;  // the slot holds a different vortex by now
    const float* u = vel + 4 * i;
    float cl = std::cos(v.lat), sl = std::sin(v.lat), cn = std::cos(v.lon), sn = std::sin(v.lon);
    v.vel[0] = u[0] * cn - u[2] * sn;                    // east
    v.vel[1] = -u[0] * sl * sn + u[1] * cl - u[2] * sl * cn;  // north
    v.hasVel = true;
  }
}

// Same-signed vortices whose cores overlap merge: the merged vortex keeps the
// combined area (storms only grow a little: they swallow small ovals). The
// freed slot is reborn elsewhere as a new small vortex.
void FlowModel::mergeVortices() {
  for (size_t i = 0; i < vort_.size(); ++i) {
    for (size_t j = i + 1; j < vort_.size(); ++j) {
      Vortex& p = vort_[i];
      Vortex& q = vort_[j];
      if (p.sign != q.sign || p.kind > kStorm || q.kind > kStorm) continue;
      float rp = std::sqrt(p.a * p.b), rq = std::sqrt(q.a * q.b);
      if (angleBetween(p, q) > 0.75f * (rp + rq)) continue;
      bool keepP = p.storm || (!q.storm && p.a * p.b >= q.a * q.b);
      Vortex& k = keepP ? p : q;
      Vortex& g = keepP ? q : p;
      float ak = k.a * k.b, ag = g.a * g.b;
      if (k.storm) {
        float na = std::min(ak + 0.25f * ag, 1.3f * k.area0);
        float s = std::sqrt(na / ak);
        k.a *= s;
        k.b *= s;
      } else {
        float w = ag / (ak + ag);
        k.lat += w * (g.lat - k.lat);
        k.lat0 += w * (g.lat0 - k.lat0);
        k.lon = std::remainder(k.lon + w * std::remainder(g.lon - k.lon, 2 * kPi), 2 * kPi);
        float aspect = k.a / k.b;
        k.b = std::min(std::sqrt((ak + ag) / aspect), 0.06f);
        k.a = aspect * k.b;
        k.vmax = std::max(k.vmax, g.vmax);
        float remaining = std::max(k.life - k.age, g.life - g.age);
        k.life = k.age + std::max(remaining, 10.0f);
      }
      spawnSmallVortex(g, false);
      ++merges_;
    }
  }
}

void FlowModel::advance(float dt) {
  time_ += dt;
  for (Wave& w : waves_) w.phase -= w.omega * dt;
  for (Vortex& v : vort_) {
    float c = std::max(std::cos(v.lat), 0.05f);
    if (v.kind == kCompanion) {  // rides on its spot, and ages with it
      const Vortex& s = vort_[v.parent];
      v.lon = s.lon;
      v.lat = s.lat + (s.lat > 0 ? 1.0f : -1.0f) * 1.3f * s.b;
      v.age = s.age;
      v.life = s.life;
      continue;
    }
    if (v.kind == kOutbreak || v.kind == kPolarRing) {  // held at its latitude
      v.lon = std::remainder(v.lon + v.drift * jetU(v.lat) / c * dt, 2 * kPi);
      continue;
    }
    if (p_.interact && v.hasVel) {
      // Carried by everything else (jets, meanders, other vortices, turbulence),
      // held near its home latitude as a stand-in for the beta-effect trapping
      // that keeps real vortices in their shear zones.
      v.lon = std::remainder(v.lon + v.vel[0] / c * dt, 2 * kPi);
      v.lat = std::clamp(v.lat + (v.vel[1] - p_.latSpring * (v.lat - v.lat0)) * dt, -1.45f, 1.45f);
    } else {
      v.lon = std::remainder(v.lon + v.drift * jetU(v.lat) / c * dt, 2 * kPi);
      v.lat = v.lat0 + v.oscAmp * std::sin(v.oscFreq * time_ + v.oscPhase);
    }
    if (v.life > 0) {
      v.age += dt;
      if (v.age > v.life) {
        if (v.kind == kStorm) makeStorm(v, false);
        else if (v.kind == kDarkSpot) makeDarkSpot(v, v.lat0, v.b, v.life, false);
        else spawnSmallVortex(v, false);
      }
    }
  }
  if (p_.interact) mergeVortices();
}

void FlowModel::pack(FlowUBO& u) const {
  std::memset(&u, 0, sizeof(u));
  // Two layers per octave, half a period apart, with triangle weights: each
  // layer is born (weight 0) with a fresh random domain offset, is carried and
  // sheared by the jets as it ages, and has faded out again by age turbPeriod_.
  int nl = 0;
  for (int o = 0; o < octaves_; ++o) {
    float w[2], tau[2], cyc[2];
    for (int i = 0; i < 2; ++i) {
      float ph = time_ / turbPeriod_ + 0.5f * i;
      cyc[i] = std::floor(ph);
      tau[i] = (ph - cyc[i]) * turbPeriod_;
      w[i] = 1 - std::fabs(2 * (ph - cyc[i]) - 1);
    }
    float norm = 1 / std::sqrt(w[0] * w[0] + w[1] * w[1]);  // keeps the variance constant
    for (int i = 0; i < 2; ++i, ++nl) {
      uint64_t key = (uint64_t(p_.seed) << 40) ^ (uint64_t(int64_t(cyc[i])) << 8) ^ uint64_t(o * 2 + i);
      for (int k = 0; k < 3; ++k) u.noiseA[nl][k] = 256 * hashUnit(key * 3 + k);
      u.noiseA[nl][3] = tau[i];
      u.noiseB[nl][0] = noiseFreq_[o];
      u.noiseB[nl][1] = noiseAmpl_[o] * w[i] * norm;
    }
  }
  std::memcpy(u.mask, mask_, sizeof(mask_));
  int nv = std::min<int>(vort_.size(), kMaxVortices);
  int nw = std::min<int>(waves_.size(), kMaxWaves);  // with the solver, only wave trains are left
  u.counts[0] = nv;
  u.counts[1] = nw;
  u.counts[2] = p_.solver ? 0 : nl;
  u.counts[3] = kLutSize;
  u.misc[0] = time_;
  u.misc[1] = p_.eddyAmp * p_.jetSpeed;
  u.misc[2] = std::max(3.0f, float(p_.eddyGrid) / p_.eddySize);
  u.misc[3] = p_.eddyRate;
  u.solver[0] = p_.solver ? 1.0f : 0.0f;
  u.solver[1] = p_.intermittency;
  u.solver[2] = p_.eddySizeTail;
  u.style[0] = p_.polarCalm[0];
  u.style[1] = p_.stormSpiral;
  u.style[2] = p_.polarCalm[1];
  u.style[3] = p_.eddySize;

  for (int i = 0; i < nv; ++i) {
    const Vortex& v = vort_[i];
    float cl = std::cos(v.lat), sl = std::sin(v.lat), cn = std::cos(v.lon), sn = std::sin(v.lon);
    VortexGPU& g = u.vort[i];
    // lon = atan2(x, z), Y is the pole.
    g.c[0] = cl * sn; g.c[1] = sl; g.c[2] = cl * cn; g.c[3] = v.height;
    g.e[0] = cn; g.e[1] = 0; g.e[2] = -sn;
    g.n[0] = -sl * sn; g.n[1] = cl; g.n[2] = -sl * cn;
    float env = 1, paint = v.paintRate;
    if (v.life > 0) {
      float t = v.age / v.life;
      env = smoothstep(0.0f, 0.15f, t) * smoothstep(1.0f, 0.8f, t);
      paint *= t < 0.3f ? env : 0.25f * env;  // strongest while forming, then keeps its core topped up
    }
    // Peak speed of a Gaussian vortex is ~0.858 Gamma / b across its short axis.
    g.k[0] = 1 / (v.a * v.a);
    g.k[1] = 1 / (v.b * v.b);
    g.k[2] = v.sign * v.vmax * v.b / 0.858f * env;
    g.k[3] = paint;
    if (p_.stormStir && v.eddyLife > 0) {
      g.e[3] = v.eddyLife;
      g.n[3] = 11.0f * float(v.gen % 97);
    }
    std::memcpy(u.vortCol[i], v.col, sizeof(v.col));
  }
  for (int i = 0; i < nw; ++i) {
    const Wave& w = waves_[i];
    u.waveA[i][0] = w.lat;
    u.waveA[i][1] = 1 / (w.width * w.width);
    u.waveA[i][2] = w.amp * (0.55f + 0.45f * std::sin(w.modFreq * time_ + w.modPhase));
    u.waveA[i][3] = w.m;
    u.waveB[i][0] = w.phase;
    u.waveB[i][1] = w.chevron;
  }
}

}  // namespace ecumene::flow
