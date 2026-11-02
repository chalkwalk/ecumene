// Ecumene's texel grid for the Voronoi passes (seed, jfa, shade): equi-angular
// faces (cube.glsl). Integer grids are storage buffers indexed
// (face * N + row) * N + column (src/core/gpu.hpp says why). These replace
// fluid_advect's dirToTexel, texelDir and texelOffset, which address a plain
// cube map.

uint grid_index(ivec3 c, int N) { return uint((c.z * N + c.y) * N + c.x); }

// The texel a direction falls in.
ivec3 grid_texel(vec3 d, int N)
{
    vec3 p = cube_face_point(d);   // face, warped a, b in [-1, 1]
    ivec2 xy = clamp(ivec2(floor((p.yz * 0.5 + 0.5) * float(N))), ivec2(0), ivec2(N - 1));
    return ivec3(xy, int(p.x));
}

vec3 grid_dir(ivec3 c, int N) { return cube_texel_direction(c.z, c.xy, N); }

// The texel at integer offset o from c, wrapping across faces. Past an edge the
// warped coordinate goes on as an angle (a = 1 is 45 degrees from the face's
// centre), so k texels past the edge land about k texels into the next face.
// Offsets that would reach 90 degrees are held just short of it.
ivec3 grid_offset(ivec3 c, ivec2 o, int N)
{
    ivec2 q = c.xy + o;
    if (all(greaterThanEqual(q, ivec2(0))) && all(lessThan(q, ivec2(N))))
        return ivec3(q, c.z);
    vec2 ab = clamp((2.0 * (vec2(q) + 0.5)) / float(N) - 1.0, vec2(-1.95), vec2(1.95));
    vec2 s = tan(ab * QUARTER_PI);
    return grid_texel(cube_face_to_cube(c.z, s.x, s.y), N);
}
