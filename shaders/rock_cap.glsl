// Helpers for rocky worlds' kernels: smoothstep, small angles, and the texel
// box a cap on the sphere covers (src/rock/rocky.cpp has the same box).

float smooth01(float x)
{
    x = clamp(x, 0.0, 1.0);
    return x * x * (3.0 - 2.0 * x);
}

// The angle between unit vectors, accurate when it is small (acos is not).
float angle_between(vec3 a, vec3 b) { return 2.0 * asin(min(1.0, 0.5 * length(a - b))); }

// The face's outward axis, and the gnomonic coordinates (sc, tc) of v on
// face f (as cube_face_point's, for any face v is in front of).
vec3 face_axis(int f)
{
    float s = (f & 1) == 0 ? 1.0 : -1.0;
    return f < 2 ? vec3(s, 0.0, 0.0) : f < 4 ? vec3(0.0, s, 0.0) : vec3(0.0, 0.0, s);
}

vec2 face_plane(int f, vec3 v)
{
    if (f == 0) return vec2(-v.z, -v.y) / v.x;
    if (f == 1) return vec2(v.z, -v.y) / -v.x;
    if (f == 2) return vec2(v.x, v.z) / v.y;
    if (f == 3) return vec2(v.x, -v.z) / -v.y;
    if (f == 4) return vec2(v.x, -v.y) / v.z;
    return vec2(-v.x, -v.y) / -v.z;
}

// The texels (x0, y0) to (x1, y1), exclusive, of face f that may lie within
// angle `reach` of c; x0 >= x1 when none. src/rock/rocky.cpp has the same.
ivec4 cap_box(int f, vec3 c, float reach, int N)
{
    float ca = dot(c, face_axis(f));
    // Every point of a face is within 54.7 degrees (0.9553 rad) of its axis.
    if (acos(clamp(ca, -1.0, 1.0)) - 0.9553 > reach)
        return ivec4(0);
    if (ca > 0.2 && reach < 0.8) {
        vec2 ab = atan(face_plane(f, c)) / QUARTER_PI;
        // A warped unit is at least 0.7 of pi/4 radians on the face; past its
        // edge (extrapolated) allow more.
        float k = all(lessThanEqual(abs(ab), vec2(1.0))) ? 1.6 : 2.5;
        vec2 centre = (ab * 0.5 + 0.5) * float(N);
        float half_width = reach / QUARTER_PI * k * 0.5 * float(N) + 2.0;
        ivec2 lo = clamp(ivec2(floor(centre - half_width)), ivec2(0), ivec2(N));
        ivec2 hi = clamp(ivec2(ceil(centre + half_width)), ivec2(0), ivec2(N));
        return ivec4(lo, hi);
    }
    return ivec4(0, 0, N, N);
}
