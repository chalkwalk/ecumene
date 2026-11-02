// Hashing and random numbers, lifted from fluid_advect's common.glsl (the same
// functions, so seeds give the same worlds).
#ifndef PI
#define PI 3.14159265358979
#endif

uvec3 pcg3d(uvec3 v) {
  v = v * 1664525u + 1013904223u;
  v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
  v ^= v >> 16u;
  v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
  return v;
}

float rand01(inout uint s) {
  s = s * 747796405u + 2891336453u;
  uint w = ((s >> ((s >> 28u) + 4u)) ^ s) * 277803737u;
  w = (w >> 22u) ^ w;
  return float(w) * (1.0 / 4294967296.0);
}

vec3 hashColour(uint id) {
  uvec3 h = pcg3d(uvec3(id, id * 7u + 3u, 11u));
  return vec3(h & 255u) / 255.0 * 0.8 + 0.2;
}
