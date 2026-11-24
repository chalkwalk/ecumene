#include "core/cube.hpp"

#include <algorithm>

#include <cmath>

namespace ecumene {

const std::array<const char *, CUBE_FACES> CUBE_FACE_NAMES = {"px", "nx", "py", "ny", "pz", "nz"};

namespace {

constexpr double QUARTER_PI = 0.78539816339744830962;

double warp(double a) { return std::tan(a * QUARTER_PI); }
double unwarp(double s) { return std::atan(s) / QUARTER_PI; }

Vec3 normalise(Vec3 v)
{
    double n = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return {v.x / n, v.y / n, v.z / n};
}

// The cube map face table of the OpenGL specification (8.13), inverted: from
// face coordinates sc (right) and tc (down), both on the unit cube, to the
// point on the cube.
Vec3 face_to_cube(int face, double sc, double tc)
{
    switch (face) {
    case 0: return {1, -tc, -sc};
    case 1: return {-1, -tc, sc};
    case 2: return {sc, 1, tc};
    case 3: return {sc, -1, -tc};
    case 4: return {sc, -tc, 1};
    default: return {-sc, -tc, -1};
    }
}

// Solid angle of the face rectangle from the face centre to (x, y), unwarped
// cube coordinates (Girard; the standard formula for cube map texel areas).
double area_to_corner(double x, double y)
{
    return std::atan2(x * y, std::sqrt(x * x + y * y + 1));
}

}   // namespace

Vec3 cube_direction(const FacePoint &p)
{
    return normalise(face_to_cube(p.face, warp(p.a), warp(p.b)));
}

FacePoint cube_face_point(const Vec3 &d)
{
    double ax = std::fabs(d.x), ay = std::fabs(d.y), az = std::fabs(d.z);
    int face;
    double sc, tc, ma;
    if (ax >= ay && ax >= az) {
        face = d.x >= 0 ? 0 : 1;
        ma = ax;
        sc = d.x >= 0 ? -d.z : d.z;
        tc = -d.y;
    } else if (ay >= az) {
        face = d.y >= 0 ? 2 : 3;
        ma = ay;
        sc = d.x;
        tc = d.y >= 0 ? d.z : -d.z;
    } else {
        face = d.z >= 0 ? 4 : 5;
        ma = az;
        sc = d.z >= 0 ? d.x : -d.x;
        tc = -d.y;
    }
    return {face, unwarp(sc / ma), unwarp(tc / ma)};
}

Vec3 cube_texel_direction(int face, int i, int j, int size)
{
    double a = (2.0 * (i + 0.5)) / size - 1.0;
    double b = (2.0 * (j + 0.5)) / size - 1.0;
    return cube_direction({face, a, b});
}

Vec3 cube_map_texel_direction(int face, int i, int j, int size)
{
    double sc = (2.0 * (i + 0.5)) / size - 1.0;
    double tc = (2.0 * (j + 0.5)) / size - 1.0;
    return normalise(face_to_cube(face, sc, tc));
}

double cube_texel_solid_angle(int i, int j, int size)
{
    double x0 = warp(2.0 * i / size - 1.0), x1 = warp(2.0 * (i + 1) / size - 1.0);
    double y0 = warp(2.0 * j / size - 1.0), y1 = warp(2.0 * (j + 1) / size - 1.0);
    return area_to_corner(x1, y1) - area_to_corner(x0, y1) - area_to_corner(x1, y0) +
           area_to_corner(x0, y0);
}

double latitude(const Vec3 &d) { return std::asin(std::fmax(-1.0, std::fmin(1.0, d.y))); }
double longitude(const Vec3 &d) { return std::atan2(d.x, d.z); }

Vec3 direction_from_lat_lon(double lat, double lon)
{
    return {std::cos(lat) * std::sin(lon), std::sin(lat), std::cos(lat) * std::cos(lon)};
}

std::vector<float> box_faces(const std::vector<float> &v, int n, int width)
{
    int r = width / 2;
    std::vector<float> tmp(v.size()), out(v.size());
    auto at = [n](int f, int j, int i) { return (std::size_t(f) * std::size_t(n) + std::size_t(j)) * std::size_t(n) + std::size_t(i); };
    for (int f = 0; f < 6; f++) {
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++) {
                double s = 0;
                for (int k = -r; k <= r; k++)
                    s += v[at(f, j, std::clamp(i + k, 0, n - 1))];
                tmp[at(f, j, i)] = float(s / width);
            }
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++) {
                double s = 0;
                for (int k = -r; k <= r; k++)
                    s += tmp[at(f, std::clamp(j + k, 0, n - 1), i)];
                out[at(f, j, i)] = float(s / width);
            }
    }
    return out;
}


std::vector<float> downsample_faces(const std::vector<float> &v, int from_n, int to_n)
{
    // Each output texel is the area-weighted mean over the input texels it
    // covers, a partly covered one counting for its covered share, so sizes
    // that don't divide read the whole face too.
    std::vector<double> w(std::size_t(from_n) * std::size_t(from_n));
    for (int j = 0; j < from_n; j++)
        for (int i = 0; i < from_n; i++)
            w[std::size_t(j) * std::size_t(from_n) + std::size_t(i)] = cube_texel_solid_angle(i, j, from_n);
    const double r = double(from_n) / double(to_n);
    std::vector<float> out(std::size_t(6) * std::size_t(to_n) * std::size_t(to_n));
    for (int f = 0; f < 6; f++)
        for (int J = 0; J < to_n; J++) {
            const double y0 = J * r, y1 = (J + 1) * r;
            for (int I = 0; I < to_n; I++) {
                const double x0 = I * r, x1 = (I + 1) * r;
                double s = 0, a = 0;
                for (int j = int(std::floor(y0)); j < std::min(from_n, int(std::ceil(y1))); j++) {
                    const double wy = std::min(y1, j + 1.0) - std::max(y0, double(j));
                    for (int i = int(std::floor(x0)); i < std::min(from_n, int(std::ceil(x1))); i++) {
                        const double wx = std::min(x1, i + 1.0) - std::max(x0, double(i));
                        const double ww = wx * wy * w[std::size_t(j) * std::size_t(from_n) + std::size_t(i)];
                        s += ww * v[(std::size_t(f) * std::size_t(from_n) + std::size_t(j)) * std::size_t(from_n) + std::size_t(i)];
                        a += ww;
                    }
                }
                out[(std::size_t(f) * std::size_t(to_n) + std::size_t(J)) * std::size_t(to_n) + std::size_t(I)] = float(s / a);
            }
        }
    return out;
}

std::vector<float> upsample_faces(const std::vector<float> &v, int from_n, int to_n)
{
    const int n = from_n;
    auto at = [&](int f, int i, int j) {
        if (i >= 0 && j >= 0 && i < n && j < n)
            return double(v[(std::size_t(f) * std::size_t(n) + std::size_t(j)) * std::size_t(n) + std::size_t(i)]);
        FacePoint p = cube_face_point(cube_texel_direction(f, i, j, n));   // past an edge: the next face's texel
        const int a = std::clamp(int((p.a * 0.5 + 0.5) * n), 0, n - 1), b = std::clamp(int((p.b * 0.5 + 0.5) * n), 0, n - 1);
        return double(v[(std::size_t(p.face) * std::size_t(n) + std::size_t(b)) * std::size_t(n) + std::size_t(a)]);
    };
    std::vector<float> out(std::size_t(6) * std::size_t(to_n) * std::size_t(to_n));
    const double scale = double(from_n) / double(to_n);
    for (int f = 0; f < 6; f++)
        for (int j = 0; j < to_n; j++)
            for (int i = 0; i < to_n; i++) {
                const double x = (i + 0.5) * scale - 0.5, y = (j + 0.5) * scale - 0.5;
                const int i0 = int(std::floor(x)), j0 = int(std::floor(y));
                const double u = x - i0, w = y - j0;
                const double s = (1 - u) * (1 - w) * at(f, i0, j0) + u * (1 - w) * at(f, i0 + 1, j0) +
                                 (1 - u) * w * at(f, i0, j0 + 1) + u * w * at(f, i0 + 1, j0 + 1);
                out[(std::size_t(f) * std::size_t(to_n) + std::size_t(j)) * std::size_t(to_n) + std::size_t(i)] = float(s);
            }
    return out;
}

}   // namespace ecumene
