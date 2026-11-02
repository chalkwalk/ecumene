// The multigrid's stencil (see solver_mg.comp), over a grid buffer BUF:
// SOLVER_STENCIL(X, BUF) defines at_X() and stencil_X(), with
// (L - k^2) psi = off - diag psi_c. A macro, so solver_mg.comp and
// solver_coarse.comp run the very same arithmetic on different buffers.
// Needs uKappa2.
#define SOLVER_STENCIL(X, BUF)                                                                   \
    GRID_SAMPLER(sample_##X, BUF, float)                                                         \
    float at_##X(ivec3 c, int dx, int dy, int N)                                                 \
    {                                                                                            \
        ivec2 q = c.xy + ivec2(dx, dy);                                                          \
        if (all(greaterThanEqual(q, ivec2(0))) && all(lessThan(q, ivec2(N))))                    \
            return BUF[grid_index(ivec3(q, c.z), N)];                                            \
        vec2 ang = ((vec2(q) + 0.5) / float(N) * 2.0 - 1.0) * QUARTER_PI;                        \
        vec2 st = tan(ang);                                                                      \
        return sample_##X(normalize(cube_face_to_cube(c.z, st.x, st.y)), N);                     \
    }                                                                                            \
    void stencil_##X(ivec3 c, int N, out float off, out float diag)                              \
    {                                                                                            \
        float h = 2.0 * QUARTER_PI / float(N);                                                   \
        vec2 ang = ((vec2(c.xy) + 0.5) / float(N) * 2.0 - 1.0) * QUARTER_PI;                     \
        vec2 cs = cos(ang), sn = sin(ang), tn = sn / cs;                                         \
        float r2 = 1.0 + tn.x * tn.x + tn.y * tn.y;                                              \
        float caa = r2 * cs.x * cs.x / (h * h), cbb = r2 * cs.y * cs.y / (h * h);                \
        float cab = r2 * 0.5 * (2.0 * sn.x * cs.x) * (2.0 * sn.y * cs.y) / (4.0 * h * h);        \
        off = caa * (at_##X(c, 1, 0, N) + at_##X(c, -1, 0, N))                                   \
            + cbb * (at_##X(c, 0, 1, N) + at_##X(c, 0, -1, N))                                   \
            + cab * (at_##X(c, 1, 1, N) - at_##X(c, -1, 1, N) - at_##X(c, 1, -1, N)              \
                     + at_##X(c, -1, -1, N));                                                    \
        diag = 2.0 * (caa + cbb) + uKappa2;                                                      \
    }
