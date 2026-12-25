// The divergence-free velocity field: u(p) = p x grad(psi)(p).
// Parameters come from FlowModel (src/flow/flow_model.*); the layout must match FlowUBO.
//
// Lifted from fluid_advect (shaders/flow.glsl, commit 6f601ac). Changed: the
// bindings are set by the including kernel, all in SDL's set 0 (FLOW_SOLVER_BINDING
// a sampler; FLOW_JET_BINDING, FLOW_PAL_BINDING, FLOW_PARAMS_BINDING read-only
// buffers); the parameter block is a storage buffer, not a uniform block, since
// SDL pushes at most 4 KiB of uniforms and it is 9.5 KiB (its std430 layout is
// the std140 one: every member is 16 bytes); and the solver cube is read through
// cube_sampler_dir() (cube.glsl), since Ecumene's cubes are equi-angular; and
// the belt eddies' cell index avoids % on negative numbers, and latitude
// comes from atan, not asin (see each). Needs
// cube.glsl and hash.glsl first.
#define MAX_VORTICES 96
#define MAX_WAVES 48
#define MAX_LAYERS 8

struct Vortex {
  vec4 c, e, n;  // centre (w: height painted into the core), local east (w: how long an eddy
                 // inside a storm lives; 0: arms painted as fluid_advect did), local north (w: seed)
  vec4 k;        // 1/a^2, 1/b^2, Gamma, paint rate
};

layout(std430, set = 0, binding = FLOW_PARAMS_BINDING) readonly buffer FlowUBO {
  vec4 uNoiseA[MAX_LAYERS];  // domain offset xyz, layer age
  vec4 uNoiseB[MAX_LAYERS];  // freq, amplitude
  ivec4 uCounts;             // vortices, waves, noise layers, lut size
  vec4 uMisc;                // time
  vec4 uMask;                // multipliers: jets, waves, vortices, turbulence
  vec4 uSolver;              // x: 1 = the barotropic solver replaces the turbulence, y: intermittency, z: eddy size tail
  vec4 uStyle;               // x: north polar calm, y: storm spiral contrast, z: south polar calm, w: eddy size
  Vortex uVort[MAX_VORTICES];
  vec4 uVortCol[MAX_VORTICES];
  vec4 uWaveA[MAX_WAVES];    // lat, 1/w^2, amplitude, m
  vec4 uWaveB[MAX_WAVES];    // phase, chevron: how far the phase leans away from the wave's axis
};

struct JetSample {
  vec4 a;  // U (eastward speed), Omega (angular speed), dOmega/dlat, F (jets' psi, detrended)
  vec4 b;  // turbulence amplitude A, dA/dlat, Ubar (smoothed U), background PV Q
};
layout(std430, set = 0, binding = FLOW_JET_BINDING) readonly buffer JetLUT { JetSample uJet[]; };
layout(set = 0, binding = FLOW_SOLVER_BINDING) uniform samplerCube uSolverTex;  // solved velocity (xyz) and psi (w)
// Band table: uPal[i] = (mean colour, cloud-top height), uPal[lut + i] = (colour spread, 0),
// uPal[2 lut + i] = (lower-deck colour, equilibrium upper-cloud opacity),
// uPal[3 lut + i] = (upper-cloud colour, opacity change per unit anomaly),
// uPal[4 lut + i], uPal[5 lut + i] = (bright / dark extreme colour, anomaly where it is reached).
layout(std430, set = 0, binding = FLOW_PAL_BINDING) readonly buffer PaletteLUT { vec4 uPal[]; };

// Latitude of a point with y = sin(latitude), y in [-1, 1]. Not asin(y):
// drivers' asin is coarse (off by up to 4e-4 radians, about a texel of a 4096
// face, in Mesa's OpenGL and for |y| > 0.5 in its Vulkan), where atan is good
// to 3e-6.
float flow_latitude(float y) { return atan(y, sqrt(max(1.0 - y * y, 0.0))); }

float lutCoord(float lat, out int i) {
  float x = (lat / PI + 0.5) * float(uCounts.w - 1);
  i = clamp(int(floor(x)), 0, uCounts.w - 2);
  return clamp(x - float(i), 0.0, 1.0);
}
JetSample jetSample(float lat) {
  int i;
  float f = lutCoord(lat, i);
  return JetSample(mix(uJet[i].a, uJet[i + 1].a, f), mix(uJet[i].b, uJet[i + 1].b, f));
}
float jetU(float lat) { return jetSample(lat).a.x; }
vec4 bandColourHeight(float lat) {
  int i;
  float f = lutCoord(lat, i);
  return mix(uPal[i], uPal[i + 1], f);
}
vec3 bandColour(float lat) { return bandColourHeight(lat).rgb; }
vec3 bandSpread(float lat) {
  int i;
  float f = lutCoord(lat, i);
  return mix(uPal[uCounts.w + i].rgb, uPal[uCounts.w + i + 1].rgb, f);
}
// Colour of band material with the given anomaly (in band spreads): from the
// mean towards the band's bright or dark extreme colour, reached at the
// anomaly stored with it, and beyond: bright features up to twice as far (on
// the Cassini map the brightest 1% lies well past the brightest tenth's mean;
// with the cap at 1.3 our bright tail was half to two thirds of its), dark ones 1.3x.
vec3 anomalyColour(float lat, float anomaly) {
  int i;
  float f = lutCoord(lat, i);
  int e = anomaly >= 0.0 ? 4 : 5;
  vec4 q = mix(uPal[e * uCounts.w + i], uPal[e * uCounts.w + i + 1], f);
  vec3 m = mix(uPal[i].rgb, uPal[i + 1].rgb, f);
  return clamp(m + (q.rgb - m) * min(abs(anomaly) / q.a, anomaly >= 0.0 ? 2.0 : 1.3), 0.0, 1.0);
}
// Lower deck (rgb, alpha_eq) and upper cloud (rgb, dAlpha per unit anomaly).
vec4 lowerDeck(float lat) {
  int i;
  float f = lutCoord(lat, i);
  return mix(uPal[2 * uCounts.w + i], uPal[2 * uCounts.w + i + 1], f);
}
vec4 upperDeck(float lat) {
  int i;
  float f = lutCoord(lat, i);
  return mix(uPal[3 * uCounts.w + i], uPal[3 * uCounts.w + i + 1], f);
}

vec3 hashGrad(vec3 i) {
  uvec3 h = pcg3d(uvec3(ivec3(i) + 4096));
  return vec3(h & 0xFFFFu) / 32767.5 - 1.0;
}

// 3D simplex noise with analytic gradient: xyz = gradient, w = value.
vec4 snoiseGrad(vec3 v) {
  const vec2 C = vec2(1.0 / 6.0, 1.0 / 3.0);
  vec3 i = floor(v + dot(v, C.yyy));
  vec3 x0 = v - i + dot(i, C.xxx);
  vec3 g = step(x0.yzx, x0.xyz);
  vec3 l = 1.0 - g;
  vec3 i1 = min(g.xyz, l.zxy);
  vec3 i2 = max(g.xyz, l.zxy);
  vec3 x1 = x0 - i1 + C.xxx;
  vec3 x2 = x0 - i2 + C.yyy;
  vec3 x3 = x0 - 0.5;
  vec3 g0 = hashGrad(i), g1 = hashGrad(i + i1), g2 = hashGrad(i + i2), g3 = hashGrad(i + 1.0);
  vec4 m = max(0.5 - vec4(dot(x0, x0), dot(x1, x1), dot(x2, x2), dot(x3, x3)), 0.0);
  vec4 m2 = m * m, m3 = m2 * m, m4 = m2 * m2;
  vec4 gx = vec4(dot(g0, x0), dot(g1, x1), dot(g2, x2), dot(g3, x3));
  vec3 grad = m4.x * g0 + m4.y * g1 + m4.z * g2 + m4.w * g3
            - 8.0 * (m3.x * gx.x * x0 + m3.y * gx.y * x1 + m3.z * gx.z * x2 + m3.w * gx.w * x3);
  return 105.0 * vec4(grad, dot(m4, gx));
}

// Belt eddies: small, short-lived Gaussian vortices, psi = G env exp(-d^2/r^2).
// Cells are latitude rows (uMisc.z per 90 degrees) cut into about square cells.
// Each row turns rigidly with the jet at its centre latitude, so an eddy moves
// as a whole with the jet where it sits, and is not sheared apart by its
// neighbours' speeds; it is just a moving Gaussian, so the flow stays exactly
// divergence-free. Two layers half a window (T) apart: in each window a cell
// may hold one eddy, with env = sin^2(pi tau / T); the envelopes of the two
// layers sum to one, so the flow neither jumps nor pulses. The chance a cell
// holds one grows with the turbulence amplitude A(lat): dense in the cyclonic
// belts, rare in the zones (the polar caps have their own vortices). 80% are
// cyclonic. The 3x3 cells around the point are checked. Returns (grad, psi).
vec4 beltEddies(vec3 p, float lat) {
  const float T = 4.0;
  float H = 0.5 * PI / uMisc.z;  // row height, radians
  int row0 = int(floor(lat / H));
  float lon = atan(p.x, p.z);
  vec3 g = vec3(0.0);
  float psi = 0.0;
  for (int L = 0; L < 2; ++L) {
    float tl = uMisc.x + 0.5 * T * float(L);
    float tau = mod(tl, T);
    uint window = uint(floor(tl / T));
    float env = sin(PI * tau / T);
    env *= env;
    for (int dr = -1; dr <= 1; ++dr) {
      int row = row0 + dr;
      float latc = (float(row) + 0.5) * H;
      if (abs(latc) > 1.25) continue;
      JetSample Jr = jetSample(latc);
      int n = max(3, int(2.0 * PI * cos(latc) / H));  // cells in the row
      float W = 2.0 * PI / float(n);
      float lonr = lon - Jr.a.y * tau;  // in the row's moving frame
      int i0 = int(floor(lonr / W));
      for (int di = -1; di <= 1; ++di) {
        int i = i0 + di;
        // The cell's index round the row, i mod n. Not ((i % n) + n) % n as in
        // fluid_advect: GLSL leaves % undefined for negative operands, and SPIR-V
        // from glslc gets it wrong where OpenGL drivers got it right. Unsigned,
        // after a shift by a multiple of n far beyond any |i| (the row turns at
        // most a few times in a window), it is defined and gives the same cells.
        uint iw = uint(i + 4096 * n) % uint(n);
        uvec3 h = pcg3d(uvec3(iw, uint(row + 1024), window * 2u + uint(L)));
        if (float(h.x & 1023u) / 1023.0 > uMisc.w * smoothstep(0.6, 1.4, Jr.b.x)) continue;
        float rx = float(h.y >> 24) / 255.0;
        float r = mix(0.12 + 0.13 * rx, 0.08 + 0.42 * rx * rx * rx, uSolver.z) * H;  // z: a few big, many small
        float clat = latc + (float(h.y & 255u) / 255.0 - 0.5) * 0.5 * H;
        float clon = (float(i) + 0.25 + 0.5 * float(h.z & 255u) / 255.0) * W + Jr.a.y * tau;
        vec3 c = vec3(cos(clat) * sin(clon), sin(clat), cos(clat) * cos(clon));
        vec3 d = p - c;
        float d2 = dot(d, d) / (r * r);
        if (d2 > 12.0) continue;
        float cyclonic = clat > 0.0 ? -1.0 : 1.0;  // positive spins clockwise seen from outside
        float sgn = ((h.x >> 10) & 255u) < 205u ? cyclonic : -cyclonic;
        float pk = sgn * uMisc.y * r / 0.858 * env * exp(-d2);  // peak speed uMisc.y
        g += -2.0 * pk * d / (r * r);
        psi += pk;
      }
    }
  }
  return vec4(g, psi);
}

// Where convection is active: outbreaks with calm regions between, wider east-west
// than north-south, slowly changing. 1 everywhere with intermittency 0; the mean stays near 1.
float outbreak(vec3 p) {
  if (uSolver.y <= 0.0 && uStyle.x <= 0.0 && uStyle.z <= 0.0) return 1.0;
  vec3 q = vec3(2.2 * p.x, 7.0 * p.y, 2.2 * p.z) + vec3(11.0, 5.0, 0.02 * uMisc.x);
  float m = smoothstep(-0.25, 0.45, snoiseGrad(q).w);
  float calm = 1.0 - (p.y > 0.0 ? uStyle.x : uStyle.z) * smoothstep(0.8, 0.92, abs(p.y));   // from about 55 degrees
  return calm * mix(1.0, 2.4 * m, uSolver.y);
}

// Stream function: xyz its ambient-space gradient (only the tangential part
// matters), w its value. `mask` scales the components (jets, waves, vortices,
// turbulence); vortex `skip` is left out (-1: none).
vec4 psiGrad(vec3 p, vec4 mask, int skip) {
  const vec3 Y = vec3(0.0, 1.0, 0.0);
  float y = clamp(p.y, -1.0, 1.0);
  float lat = flow_latitude(y);
  float cl = max(sqrt(max(1.0 - y * y, 0.0)), 1e-3);
  vec3 gradLat = (Y - y * p) / cl;
  JetSample J = jetSample(lat);
  vec3 g = vec3(0.0);
  float psi = mask.x * J.a.w;  // detrended: only the relief pass uses psi's value

  // Zonal jets: psi = F(y) with F' chosen so the eastward speed is U(lat).
  g += mask.x * Y * (-J.a.x / cl);

  // Meanders: psi = E(lat) cos(m lon + phase).
  if (uCounts.y > 0 && mask.y != 0.0) {
    float clw = max(cl, 0.05);
    vec3 gradLatW = (Y - y * p) / clw;
    vec3 gradLon = vec3(p.z, 0.0, -p.x) / (clw * clw);
    float lon = atan(p.x, p.z);
    vec3 gw = vec3(0.0);
    float pw = 0.0;
    for (int k = 0; k < uCounts.y; ++k) {
      vec4 A = uWaveA[k];
      float d = lat - A.x;
      float q = d * d * A.y;
      if (q > 9.0) continue;
      float E = A.z * exp(-q);
      float s = sqrt(d * d + 1e-4);           // the crests bend into a V at the axis
      float arg = A.w * lon + uWaveB[k].x + uWaveB[k].y * s;
      pw += E * cos(arg);
      gw += (-2.0 * d * A.y * E * cos(arg) - E * sin(arg) * uWaveB[k].y * d / s) * gradLatW - (E * A.w * sin(arg)) * gradLon;
    }
    g += mask.y * gw;
    psi += mask.y * pw;
  }

  // Vortices: psi = Gamma exp(-Q).
  if (mask.z != 0.0) {
    vec3 gv = vec3(0.0);
    float pv = 0.0;
    for (int k = 0; k < uCounts.x; ++k) {
      if (k == skip) continue;
      Vortex V = uVort[k];
      vec3 d = p - V.c.xyz;
      float de = dot(d, V.e.xyz), dn = dot(d, V.n.xyz), dc = dot(d, V.c.xyz);
      float Q = de * de * V.k.x + (dn * dn + dc * dc) * V.k.y;
      if (Q > 16.0) continue;
      float pk = V.k.z * exp(-Q);
      pv += pk;
      gv -= 2.0 * pk * (de * V.k.x * V.e.xyz + (dn * V.n.xyz + dc * V.c.xyz) * V.k.y);
    }
    g += mask.z * gv;
    psi += mask.z * pv;
  }

  // Turbulence: psi = A(lat) sum_l amp_l n(f_l R(-Omega(lat) tau_l) p + offset_l).
  // Each layer is carried round by the jets (rotation about the pole by the
  // angle the jet has moved since the layer was born), so it shears with them.
  if (mask.w != 0.0 && uSolver.x > 0.0) {
    // u = p x g for g = u x p, since u is tangent.
    vec4 s = textureLod(uSolverTex, cube_sampler_dir(p), 0.0);
    g += mask.w * cross(s.xyz, p);
    psi += mask.w * s.w;
  } else if (mask.w != 0.0) {
    vec3 gt = vec3(0.0);
    float pt = 0.0;
    for (int l = 0; l < uCounts.z; ++l) {
      float tau = uNoiseA[l].w, f = uNoiseB[l].x;
      float th = -J.a.y * tau;
      float c = cos(th), s = sin(th);
      vec3 q = vec3(c * p.x + s * p.z, p.y, c * p.z - s * p.x);
      vec4 n = snoiseGrad(f * q + uNoiseA[l].xyz);
      vec3 gq = n.xyz;
      vec3 gRot = vec3(c * gq.x - s * gq.z, gq.y, s * gq.x + c * gq.z);  // R^T grad
      float dth = dot(gq, vec3(q.z, 0.0, -q.x));                          // dn/dtheta / f
      vec3 gradN = f * (gRot + dth * (-tau * J.a.z) * gradLat);
      gt += uNoiseB[l].y * (J.b.x * gradN + n.w * J.b.y * gradLat);
      pt += uNoiseB[l].y * J.b.x * n.w;
    }
    g += mask.w * gt;
    psi += mask.w * pt;
  }
  if (mask.w != 0.0 && uMisc.y > 0.0 && uSolver.x == 0.0) {
    vec4 e = beltEddies(p, lat);
    g += mask.w * e.xyz;
    psi += mask.w * e.w;
  }
  return vec4(g, psi);
}

vec3 gradPsi(vec3 p, vec4 mask, int skip) { return psiGrad(p, mask, skip).xyz; }
vec3 velocity(vec3 p) { return cross(p, gradPsi(p, uMask, -1)); }
vec3 velocityMasked(vec3 p, vec4 mask) { return cross(p, gradPsi(p, mask, -1)); }

// Vertical vorticity from the circulation around a small square at p.
float vorticity(vec3 p, float h, vec4 mask) {
  vec3 t1 = normalize(abs(p.y) < 0.99 ? vec3(p.z, 0.0, -p.x) : vec3(1.0, 0.0, 0.0));
  vec3 t2 = cross(p, t1);
  float dv2 = dot(velocityMasked(normalize(p + h * t1), mask) - velocityMasked(normalize(p - h * t1), mask), t2);
  float dv1 = dot(velocityMasked(normalize(p + h * t2), mask) - velocityMasked(normalize(p - h * t2), mask), t1);
  return (dv2 - dv1) / (2.0 * h);
}
