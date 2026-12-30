// A dry world's polar ice: how far a place lies inside the cap's edge, and the
// troughs cut in the ice. Needs rock_cap.glsl and rock_noise.glsl.
//
// Cold air drains off the dome, turned aside by the world's spin, and cuts
// across its path: long troughs, evenly spaced, whose sunward walls lose their
// frost and show the dust laid down in the ice (Smith & Holt 2010, on Mars). They
// wind out from the pole at the wind's angle; with no spin they ring it. Their
// spacing goes with the ice's thickness.
const float TROUGH_SPACING = 17.0;   // over the ice's thickness at the pole (Mars: ~60 km on ~3.5)

// The cap's edge, degrees of latitude (the southern cap is the smaller).
// A locked world has one, about its midnight point.
float polar_limit(vec3 d, float caps, float locked)
{
    return locked > 0.5 || d.y > 0.0 ? caps : caps + 3.0;
}

// The direction with the cold pole at +y: the spin's own, or midnight (-x) on a locked world.
vec3 polar_frame(vec3 d, float locked) { return locked > 0.5 ? vec3(d.y, -d.x, d.z) : d; }

// Degrees inside the edge, ragged at every scale: broad lobes, then patches.
// A locked world's wanders far more: no season sweeps it to a circle, and the
// frost lies where hollows and slopes keep the low sun off.
float polar_into(vec3 d, float limit, float locked)
{
    float lat = degrees(asin(clamp(d.y, -1.0, 1.0)));   // from the terminator, on a locked world
    if (locked < 0.5)
        lat = abs(lat);
    if (lat < limit - 16.0 - 14.0 * locked)
        return -16.0;
    // Sunward it soon stops: past the line the sun stands as high as the place
    // is far, and ten degrees reach into any hollow on an airless world.
    float wander = locked * (16.0 * fbm(d, 2.6, 4, 0.5) + 6.0 * fbm(d + vec3(4.4), 13.0, 5, 0.62));
    lat += wander > 0.0 ? 9.0 * wander / (9.0 + wander) : wander;
    return lat - limit + 2.6 * fbm(d, 6.0, 5, 0.55) + 1.1 * fbm(d, 55.0, 4, 0.65);
}

// How deep in a trough, 0 to 1. radius_km: the world's; sheet: the ice's
// thickness 1 km in from its edge, km (it grows as the root of the way in);
// turn: the wind's angle from straight downhill, radians; texel_km: the bake's.
float polar_trough(vec3 d, float limit, float radius_km, float sheet, float turn, float texel_km)
{
    float r = radius_km * asin(clamp(length(d.xz), 0.0, 1.0));   // from the pole
    float reach = radius_km * radians(90.0 - limit);
    if (reach <= 0.0 || r > 1.4 * reach)
        return 0.0;
    float spacing = TROUGH_SPACING * sheet * sqrt(reach), k = 2.0 * 3.14159265 / spacing;
    float arms = round(0.55 * reach * k * sin(turn));   // the winding, true to the wind's angle half way out
    float phase = k * cos(turn) * r + sign(d.y) * arms * atan(d.x, d.z) + 2.2 * fbm(d - vec3(3.3), 3.5, 2, 0.5) + 3.0 * fbm(d, 10.0, 4, 0.55);
    float cut = smooth01((cos(phase) - 0.35) / 0.45);
    cut *= smooth01(0.6 + 1.3 * fbm(d + vec3(5.7), 16.0, 4, 0.55));   // no trough runs the whole way round
    cut *= smooth01((r / reach - 0.12) / 0.2);                        // the summit is calm
    return cut * smooth01(spacing / (4.0 * texel_km) - 0.5);           // and none finer than the map can hold
}
