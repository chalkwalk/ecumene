// What a rocky world's surface shows, each part quick and run on its own
// (test_look WORLDS PART): the monsoon's reach, a locked world's ice edge, an
// old sea's salt, the deep sea's colour. The long bakes are test_rocky's.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "check.hpp"
#include "core/bake.hpp"
#include "core/cube.hpp"
#include "core/gpu.hpp"
#include "core/world.hpp"
#include "rock/rocky.hpp"

using namespace ecumene;

namespace {

using rock::History;

double dot(const Vec3 &a, const Vec3 &b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
double lat_deg(const Vec3 &d) { return std::asin(std::clamp(d.y, -1.0, 1.0)) * 180 / M_PI; }
double lon_deg(const Vec3 &d) { return std::atan2(d.x, d.z) * 180 / M_PI; }

template <class F> void each_texel(int n, F &&f)
{
    for (int face = 0, t = 0; face < 6; face++)
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++, t++)
                f(std::size_t(t), cube_texel_direction(face, i, j, n), cube_texel_solid_angle(i, j, n));
}

// monsoon_no_meridian_step: land north of 12 N, and south of it only east of
// the meridian 0. The sea to the south-west draws the monsoon in over the land
// near the corner too, so its rain fades over degrees of longitude, not a texel.
void monsoon(Device &device)
{
    const int n = 256;
    const std::size_t texels = std::size_t(6) * n * n;
    std::vector<float> h(texels);
    each_texel(n, [&](std::size_t t, const Vec3 &d, double) {
        h[t] = lat_deg(d) > 12 || lon_deg(d) > 0 ? 0.5f : -3.0f;
    });
    Buffer height(device, texels * 4), flood(device, texels * 16), climate(device, texels * 16);
    height.upload(h);
    struct {
        float sea, hadley, gyre, pad;
    } u = {0, 30, 0, 0};
    Kernel::Layout layout;
    layout.read_buffers = 1;
    layout.buffers = 2;
    layout.uniforms = 1;
    Kernel kernel(device, "rock_moisture", layout);
    Bindings b;
    b.read_buffers = {&height};
    b.buffers = {&flood, &climate};
    b.uniforms = {{&u, sizeof u}};
    kernel.run_all_faces(b, n);
    const std::vector<float> c = climate.read<float>();
    // Along 20 N: the monsoon's rain by degree of longitude.
    std::vector<double> sum(60, 0), count(60, 0);
    each_texel(n, [&](std::size_t t, const Vec3 &d, double) {
        const double lon = lon_deg(d) + 30;
        if (std::abs(lat_deg(d) - 20) < 1 && lon >= 0 && lon < 60)
            sum[std::size_t(lon)] += c[t * 4 + 2], count[std::size_t(lon)]++;
    });
    double lo = 1e9, hi = -1e9, step = 0;
    for (std::size_t k = 0; k < 60; k++) {
        const double v = sum[k] / count[k];
        lo = std::min(lo, v), hi = std::max(hi, v);
        if (k)
            step = std::max(step, std::abs(v - sum[k - 1] / count[k - 1]));
    }
    std::fprintf(stderr, "monsoon: %.3f to %.3f, largest step a degree %.3f\n", lo, hi, step);
    CHECK(hi > 0.2 && lo < 0.05);
    CHECK(step < 0.2 * (hi - lo));
}

// locked_ice_frays: an ocean world that keeps one face to its star has its
// ice edge near a circle round the noon point, frayed by the sea's eddies.
void locked(Device &device, const std::string &worlds)
{
    World w = load_world(worlds + "/twins/earth_twin.toml");
    w.numbers["composition.water"] = 6;   // the sea everywhere
    rock::RockyDescription d = rocky_description(w);
    d.values["tidally_locked"] = 1;
    d.values["insolation"] = 0.8;
    d.values["erosion"] = 0, d.values["continents"] = 0;   // no history to run: the sea hides it
    const int n = 128;
    rock::RockyStats st;
    const BakedWorld b = rock::bake_rocky(device, d, n, &st);
    double s = 0, s2 = 0, c = 0;
    each_texel(n, [&](std::size_t t, const Vec3 &v, double) {
        const double ice = b.detail[t * 4 + 2];
        if (ice > 0.4 && ice < 0.6) {
            const double a = std::acos(std::clamp(v.x, -1.0, 1.0)) * 180 / M_PI;
            s += a, s2 += a * a, c++;
        }
    });
    const double sd = std::sqrt(std::max(s2 / c - (s / c) * (s / c), 0.0));
    std::fprintf(stderr, "locked: ocean %.2f, ice edge at %.1f degrees from noon, spread %.2f (%.0f texels)\n",
                 st.ocean_share, s / c, sd, c);
    CHECK(c > 50);
    CHECK(sd > 1.5);
}

// deep_sea_opaque: sunlight fades within ~200 m of water, so past a shelf the
// sea's colour says nothing of its floor (its plankton tint it by climate).
void deep_sea(Device &device, const std::string &worlds)
{
    World w = load_world(worlds + "/twins/earth_twin.toml");
    w.numbers["composition.water"] = 4;   // drowned land under open water
    rock::RockyDescription d = rocky_description(w);
    d.values["clouds"] = 0;
    const int n = 128;
    rock::RockyStats st;
    History held;
    const BakedWorld b = rock::bake_rocky(device, d, n, &st, false, &held);
    // Within a band of latitude, the colour over drowned heights against the abyss.
    double shallow = 0, ns = 0, deep = 0, nd = 0;
    each_texel(n, [&](std::size_t t, const Vec3 &v, double) {
        const double depth = st.sea_level_km - held.height[t];
        if (std::abs(lat_deg(v)) > 35 || b.detail[t * 4 + 2] > 0.01)
            return;
        const double blue = b.albedo[t * 4 + 2];
        if (depth > 0.6 && depth < 2)
            shallow += blue, ns++;
        if (depth > 4)
            deep += blue, nd++;
    });
    std::fprintf(stderr, "deep sea: blue %.4f at 0.6-2 km (%.0f texels), %.4f past 4 km (%.0f)\n", shallow / ns, ns,
                 deep / nd, nd);
    CHECK(ns > 100 && nd > 100);
    CHECK(std::abs(shallow / ns / (deep / nd) - 1) < 0.08);
}

// An old sea's bed: one body of water, from the broadest low.
void old_sea()
{
    const int n = 48;
    const std::size_t texels = std::size_t(6) * n * n;
    std::vector<float> h(texels), broad(texels);
    std::vector<double> area(texels);
    const Vec3 a{0, 0, 1}, b{0, 0, -1};
    each_texel(n, [&](std::size_t t, const Vec3 &d, double w) {
        const double A = std::acos(std::clamp(dot(d, a), -1.0, 1.0)), B = std::acos(std::clamp(dot(d, b), -1.0, 1.0));
        // A wide basin 2 km deep; far from it, a small pit as deep.
        h[t] = float(A < 0.6 ? -2 * (1 - A / 0.6) : B < 0.12 ? -2 * (1 - B / 0.12) : 0);
        broad[t] = float(A < 0.6 ? -1 : 0);
        area[t] = w;
    });
    const std::vector<float> depth = rock::detail::old_sea_depth(h, broad, area, n, 0.02);
    double held = 0, sphere = 0, pit = 0;
    each_texel(n, [&](std::size_t t, const Vec3 &d, double w) {
        held += w * depth[t], sphere += w;
        if (dot(d, b) > 0.9)
            pit = std::max(pit, double(depth[t]));
    });
    std::fprintf(stderr, "old sea: holds %.4f km (0.02 asked), %.3f km in a pit apart from it\n", held / sphere, pit);
    CHECK_NEAR(held / sphere, 0.02, 0.002);   // one_body_holds_the_water
    CHECK(pit == 0);                          // pits_apart_stay_dry
}

// salt_before_later_craters: the bed is laid when the sea dried, so what
// landed since shows no salt; and most of an old one is under dust by now.
void salt(Device &device, const std::string &worlds)
{
    World w = load_world(worlds + "/twins/mars_twin.toml");
    rock::RockyDescription d = rocky_description(w);
    d.values["dust"] = 0;   // draws small craters too
    rock::RockyStats old_, young;
    History held;
    rock::bake_rocky(device, d, 256, &old_, false, &held);
    d.values["dried_gyr"] = 0.2;   // the same ground, its sea dried lately
    rock::bake_rocky(device, d, 256, &young, false, &held);
    std::fprintf(stderr, "salt: dried 0.2 Gyr ago, on %.4f of the world; as derived, %.4f; in %d later craters, %d salted\n",
                 young.salt_share, old_.salt_share, old_.later_craters, old_.later_salted);
    CHECK(old_.later_craters > 5);
    CHECK(old_.later_salted == 0);
    CHECK(young.salt_share > 0.005);
    CHECK(old_.salt_share < 0.4 * young.salt_share);
}

}   // namespace

int main(int argc, char **argv)
{
    const std::string worlds = argc > 1 ? argv[1] : "worlds", part = argc > 2 ? argv[2] : "";
    auto on = [&](const char *p) { return part.empty() || part == p; };
    if (on("salt"))
        old_sea();
    std::unique_ptr<Device> device;
    try {
        device = Device::create_headless();
    } catch (const GpuError &e) {
        std::fprintf(stderr, "look: GPU part skipped, %s\n", e.what());
        return g_failures ? 1 : 77;
    }
    if (on("monsoon"))
        monsoon(*device);
    if (on("locked"))
        locked(*device, worlds);
    if (on("deep_sea"))
        deep_sea(*device, worlds);
    if (on("salt"))
        salt(*device, worlds);
    return test_result("look");
}
