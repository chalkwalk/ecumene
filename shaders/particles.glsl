// Particles: their layout and cell ellipses, lifted from fluid_advect's
// common.glsl (6f601ac) unchanged. cubeDir, cubeFaceST and dirToTexel are the
// plain (unwarped) cube with fluid_advect's face conventions, which are the
// same as Ecumene's; they address the convective-event grid, a pattern laid
// over the sphere, not Ecumene's texel grid (see cube.glsl for that).
struct Particle {
  vec4 pos;   // xyz unit position, w packed ellipse shape (see packShape)
  vec4 col;   // rgb colour, a relax weight (1 = band material, 0 = storm material)
  vec4 misc;  // x remaining life, y cloud-top height, z colour anomaly (in band spreads)
};

// Each particle's cell is an ellipse of area pi r0^2 (r0 = mean particle
// spacing; the area is conserved because the flow is divergence-free) with
// semi-axes sigma1 = s r0 along angle theta from local east, and sigma2 = r0 / s.
// theta and s are packed as two halves into pos.w, so the Voronoi passes read
// only 16 bytes per particle.
vec3 localEast(vec3 p) {
  vec3 e = abs(p.y) < 0.9999 ? vec3(p.z, 0.0, -p.x) : vec3(1.0, 0.0, 0.0);
  return normalize(e - dot(e, p) * p);
}
float packShape(float theta, float s) { return uintBitsToFloat(packHalf2x16(vec2(theta, s))); }
vec2 unpackShape(float w) { return unpackHalf2x16(floatBitsToUint(w)); }  // theta, s
vec3 majorDir(vec3 p, float theta) {
  vec3 e = localEast(p);
  return cos(theta) * e + sin(theta) * cross(p, e);
}

// Squared distance from direction d to the cell centre at pos, in units of r0^2,
// isotropic or measured in the particle's ellipse. Gnomonic projection onto the
// tangent plane.
float cellDist2(vec3 d, vec4 pos, float invR02, bool aniso) {
  float c = dot(d, pos.xyz);
  if (c <= 0.05) return 1e30;
  vec3 delta = d / c - pos.xyz;
  if (!aniso) return dot(delta, delta) * invR02;
  vec2 sh = unpackShape(pos.w);
  vec3 a = majorDir(pos.xyz, sh.x);
  float pm = dot(delta, a), pn = dot(delta, cross(pos.xyz, a));
  float s2 = sh.y * sh.y;
  return (pm * pm / s2 + pn * pn * s2) * invR02;
}

// Direction through face f at face coordinates st in [-1,1] (any st works:
// values outside the face give directions belonging to a neighbouring face).
vec3 cubeDir(int f, vec2 st) {
  switch (f) {
    case 0: return vec3(1.0, -st.y, -st.x);
    case 1: return vec3(-1.0, -st.y, st.x);
    case 2: return vec3(st.x, 1.0, st.y);
    case 3: return vec3(st.x, -1.0, -st.y);
    case 4: return vec3(st.x, -st.y, 1.0);
    default: return vec3(-st.x, -st.y, -1.0);
  }
}

// xy: st in [-1,1], z: face index.
vec3 cubeFaceST(vec3 d) {
  vec3 a = abs(d);
  if (a.x >= a.y && a.x >= a.z)
    return d.x > 0.0 ? vec3(vec2(-d.z, -d.y) / a.x, 0.0) : vec3(vec2(d.z, -d.y) / a.x, 1.0);
  if (a.y >= a.z)
    return d.y > 0.0 ? vec3(vec2(d.x, d.z) / a.y, 2.0) : vec3(vec2(d.x, -d.z) / a.y, 3.0);
  return d.z > 0.0 ? vec3(vec2(d.x, -d.y) / a.z, 4.0) : vec3(vec2(-d.x, -d.y) / a.z, 5.0);
}

ivec3 dirToTexel(vec3 d, int N) {
  vec3 fs = cubeFaceST(d);
  ivec2 xy = clamp(ivec2(floor((fs.xy * 0.5 + 0.5) * float(N))), ivec2(0), ivec2(N - 1));
  return ivec3(xy, int(fs.z));
}
