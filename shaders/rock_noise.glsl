// Smooth noise of direction, as rocky_planet.py's Noise: a periodic 64^3
// lattice of Gaussian values, read through the interpolating cubic B-spline
// (scipy's spline_filter then map_coordinates, order 3, grid-wrap). The
// lattice arrives already prefiltered (src/rock/rocky.cpp), so here it is the
// plain B-spline sum. Define ROCK_LATTICE_BINDING (set 0) before including;
// needs rock_cap.glsl.

layout(std430, set = 0, binding = ROCK_LATTICE_BINDING) readonly buffer Lattice { float lattice[]; };

const int ROCK_LATTICE = 64;

float lattice_at(ivec3 i)
{
    i &= ROCK_LATTICE - 1;
    return lattice[(i.x * ROCK_LATTICE + i.y) * ROCK_LATTICE + i.z];
}

vec4 bspline_weights(float t)
{
    float t2 = t * t, t3 = t2 * t, u = 1.0 - t;
    return vec4(u * u * u, 3.0 * t3 - 6.0 * t2 + 4.0, -3.0 * t3 + 3.0 * t2 + 3.0 * t + 1.0, t3) / 6.0;
}

// Noise.at(d, f, offset)
float noise_at(vec3 d, float f, float offset)
{
    vec3 p = d * f + offset + float(ROCK_LATTICE / 2);
    vec3 fl = floor(p);
    vec3 t = p - fl;
    ivec3 i0 = ivec3(fl) - 1;
    vec4 wx = bspline_weights(t.x), wy = bspline_weights(t.y), wz = bspline_weights(t.z);
    float s = 0.0;
    for (int a = 0; a < 4; a++)
        for (int b = 0; b < 4; b++) {
            float row = 0.0;
            for (int c = 0; c < 4; c++)
                row += wz[c] * lattice_at(i0 + ivec3(a, b, c));
            s += wx[a] * wy[b] * row;
        }
    return s;
}

// Noise.fbm(d, f, octaves, gain)
float fbm(vec3 d, float f, int octaves, float gain)
{
    float s = 0.0, amp = 1.0, freq = f;
    for (int i = 0; i < octaves; i++) {
        s += amp * noise_at(d, freq, 7.3 * float(i));
        amp *= gain;
        freq *= 2.03;
    }
    return s;
}
