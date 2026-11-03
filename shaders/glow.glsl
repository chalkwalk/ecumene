// How brightly something hot glows, in the emission map's unit (src/core/glow.hpp,
// which this matches): radiance over that of a white surface under the Sun at
// Earth, at 610, 550 and 465 nm.
vec3 blackbody_glow(float kelvin)
{
    if (kelvin < 300.0)
        return vec3(0.0);
    const vec3 lambda_m = vec3(610e-9, 550e-9, 465e-9);
    const vec3 sun = vec3(1.70, 1.85, 2.00);
    vec3 x = 1.438777e-2 / (lambda_m * kelvin);
    // 1.191043e-16 / l^5 * 1e-9, with l in m: written per band to stay in float range.
    const vec3 scale = vec3(1.191043e-16 / 8.44596e-32, 1.191043e-16 / 5.03284e-32, 1.191043e-16 / 2.18505e-32) * 1e-9;
    vec3 b = scale / (exp(min(x, vec3(80.0))) - 1.0);
    return b / (sun / 3.14159265);
}
