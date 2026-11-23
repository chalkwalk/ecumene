// The cube sphere (DESIGN.md §3; conventions in docs/conventions.md).
//
// A world is six square faces in the order +X, -X, +Y, -Y, +Z, -Z, each
// oriented as a cube map face in OpenGL and Vulkan. +Y is the north pole;
// longitude 0 is at +Z and grows eastward, toward +X.
//
// Inside Ecumene, texels are spread over each face with the equi-angular warp:
// a texel coordinate a in [-1, 1] lies on the face at tan(a * pi / 4), so
// texels subtend near-equal angles. Their areas then differ by at most
// CUBE_AREA_RATIO over the sphere, where a plain cube map's differ by about 5.2.
// A game's cube map sampler expects plain faces, so outputs are resampled to
// them (cube_map_texel_direction) unless asked for the warped layout.
//
// shaders/cube.glsl is the same code for the GPU; tests/test_cube.cpp holds
// the two to each other's conventions.
#pragma once

#include <array>
#include <vector>

namespace ecumene {

struct Vec3 {
    double x = 0, y = 0, z = 0;
};

constexpr int CUBE_FACES = 6;
extern const std::array<const char *, CUBE_FACES> CUBE_FACE_NAMES;   // "px", "nx", ...
constexpr double CUBE_AREA_RATIO = 1.42;   // largest texel over smallest; tests check it

// A point on a face: a and b are warped texel coordinates in [-1, 1], a to the
// right along a row, b down the rows.
struct FacePoint {
    int face = 0;
    double a = 0, b = 0;
};

// Unit direction from the centre of the world through a face point.
Vec3 cube_direction(const FacePoint &p);

// The face point a direction passes through; the inverse of cube_direction.
// On an edge or corner, the lowest-numbered face of those that share it.
FacePoint cube_face_point(const Vec3 &dir);

// Direction through the centre of texel (i, j) -- column i, row j -- of a face
// of size x size texels.
Vec3 cube_texel_direction(int face, int i, int j, int size);

// The same for a plain, unwarped cube map face, as games sample them.
Vec3 cube_map_texel_direction(int face, int i, int j, int size);

// Solid angle of texel (i, j), in steradians; the six faces sum to 4 pi.
double cube_texel_solid_angle(int i, int j, int size);

// Latitude and east longitude of a direction, in radians.
double latitude(const Vec3 &dir);
double longitude(const Vec3 &dir);
Vec3 direction_from_lat_lon(double lat, double lon);

// A box filter of odd width over each face of a one-channel grid (faces of
// n x n, face by face, rows from the top), edges clamped (ndimage's 'nearest').
std::vector<float> box_faces(const std::vector<float> &v, int n, int width);

// Between cube grids whose sizes divide: down by area-weighted means (the
// area-weighted mean is kept exactly), up bilinearly, across face edges.
std::vector<float> downsample_faces(const std::vector<float> &v, int from_n, int to_n);
std::vector<float> upsample_faces(const std::vector<float> &v, int from_n, int to_n);

}   // namespace ecumene
