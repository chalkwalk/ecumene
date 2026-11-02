// The cube sphere's conventions (src/core/cube.hpp, docs/conventions.md).

#include <algorithm>
#include <cmath>
#include <random>

#include "check.hpp"
#include "core/cube.hpp"

using namespace ecumene;

namespace {

constexpr double PI = 3.14159265358979323846;

double dot(const Vec3 &a, const Vec3 &b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

void round_trip()
{
    std::mt19937 rng(1);
    std::normal_distribution<double> n;
    for (int k = 0; k < 20000; ++k) {
        Vec3 d{n(rng), n(rng), n(rng)};
        double len = std::sqrt(dot(d, d));
        d = {d.x / len, d.y / len, d.z / len};
        FacePoint p = cube_face_point(d);
        CHECK(p.a >= -1 && p.a <= 1 && p.b >= -1 && p.b <= 1);
        Vec3 back = cube_direction(p);
        CHECK_NEAR(dot(back, d), 1.0, 1e-12);
    }
}

// Faces are oriented as OpenGL and Vulkan cube maps: these are the specification's
// face table at each face's centre, top-left texel and the direction of a row.
void orientation()
{
    const Vec3 centres[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    // Unwarped direction of the top-left corner (sc = -1, tc = -1) of each face.
    const Vec3 corners[6] = {{1, 1, 1}, {-1, 1, -1}, {-1, 1, -1}, {-1, -1, 1}, {-1, 1, 1}, {1, 1, -1}};
    for (int f = 0; f < 6; ++f) {
        Vec3 c = cube_direction({f, 0, 0});
        CHECK_NEAR(dot(c, centres[f]), 1.0, 1e-12);
        Vec3 corner = cube_direction({f, -1, -1});
        Vec3 want = corners[f];
        double len = std::sqrt(dot(want, want));
        CHECK_NEAR(dot(corner, want) / len, 1.0, 1e-12);
    }
}

void solid_angles()
{
    for (int size : {1, 7, 64, 256}) {
        double sum = 0, lo = 1e9, hi = 0;
        for (int j = 0; j < size; ++j)
            for (int i = 0; i < size; ++i) {
                double s = cube_texel_solid_angle(i, j, size);
                sum += s;
                lo = std::min(lo, s);
                hi = std::max(hi, s);
            }
        CHECK_NEAR(sum * 6, 4 * PI, 1e-9);
        if (size >= 64) {
            // The documented ratio is honest: within 2% above the measured one.
            CHECK(hi / lo <= CUBE_AREA_RATIO);
            CHECK(hi / lo >= CUBE_AREA_RATIO / 1.02);
        }
    }
}

void geography()
{
    CHECK_NEAR(latitude({0, 1, 0}), PI / 2, 1e-12);
    CHECK_NEAR(longitude({0, 0, 1}), 0.0, 1e-12);
    CHECK_NEAR(longitude({1, 0, 0}), PI / 2, 1e-12);   // east is toward +X
    Vec3 d = direction_from_lat_lon(0.3, -2.0);
    CHECK_NEAR(latitude(d), 0.3, 1e-12);
    CHECK_NEAR(longitude(d), -2.0, 1e-12);
}

}   // namespace

int main()
{
    round_trip();
    orientation();
    solid_angles();
    geography();
    return test_result("cube");
}
