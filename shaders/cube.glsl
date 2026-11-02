// The cube sphere on the GPU: the same conventions as src/core/cube.hpp, which
// documents them. tests/test_bake.cpp checks the two agree.

const float QUARTER_PI = 0.78539816339744830962;

vec3 cube_face_to_cube(int face, float sc, float tc)
{
    if (face == 0) return vec3(1.0, -tc, -sc);
    if (face == 1) return vec3(-1.0, -tc, sc);
    if (face == 2) return vec3(sc, 1.0, tc);
    if (face == 3) return vec3(sc, -1.0, -tc);
    if (face == 4) return vec3(sc, -tc, 1.0);
    return vec3(-sc, -tc, -1.0);
}

// Unit direction through warped face coordinates (a, b) in [-1, 1].
vec3 cube_direction(int face, vec2 ab)
{
    vec2 s = tan(ab * QUARTER_PI);
    return normalize(cube_face_to_cube(face, s.x, s.y));
}

// Direction through the centre of texel `texel` of a face `size` texels wide.
vec3 cube_texel_direction(int face, ivec2 texel, int size)
{
    vec2 ab = (2.0 * (vec2(texel) + 0.5)) / float(size) - 1.0;
    return cube_direction(face, ab);
}

// The face and warped coordinates a direction passes through.
vec3 cube_face_point(vec3 d)
{
    vec3 m = abs(d);
    float face, sc, tc, ma;
    if (m.x >= m.y && m.x >= m.z) {
        face = d.x >= 0.0 ? 0.0 : 1.0; ma = m.x;
        sc = d.x >= 0.0 ? -d.z : d.z; tc = -d.y;
    } else if (m.y >= m.z) {
        face = d.y >= 0.0 ? 2.0 : 3.0; ma = m.y;
        sc = d.x; tc = d.y >= 0.0 ? d.z : -d.z;
    } else {
        face = d.z >= 0.0 ? 4.0 : 5.0; ma = m.z;
        sc = d.z >= 0.0 ? d.x : -d.x; tc = -d.y;
    }
    return vec3(face, atan(vec2(sc, tc) / ma) / QUARTER_PI);
}

// The direction to give a hardware cube sampler (samplerCube) so that it finds
// the texel of Ecumene's equi-angular faces that `d` passes through. The
// sampler takes the face from the major axis and reads plain cube coordinates,
// so it is handed the plain direction whose coordinates are d's warped ones.
// The warp leaves face edges where they are, so seamless filtering across
// edges and mip levels still read the right neighbours.
vec3 cube_sampler_dir(vec3 d)
{
    vec3 p = cube_face_point(d);
    return cube_face_to_cube(int(p.x), p.y, p.z);
}
