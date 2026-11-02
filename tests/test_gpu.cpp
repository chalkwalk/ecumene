// The GPU layer: buffers, cubes, mip levels, and sampling Ecumene's warped
// cubes through a hardware cube sampler (cube_sampler_dir in cube.glsl),
// including across face edges and corners. Skipped (77) with no GPU.

#include <cmath>
#include <random>

#include "check.hpp"
#include "core/cube.hpp"
#include "core/gpu.hpp"

using namespace ecumene;

namespace {

constexpr double PI = 3.14159265358979323846;

std::vector<float> direction_texels(int size)
{
    std::vector<float> t;
    for (int f = 0; f < CUBE_FACES; ++f)
        for (int j = 0; j < size; ++j)
            for (int i = 0; i < size; ++i) {
                Vec3 d = cube_texel_direction(f, i, j, size);
                t.insert(t.end(), {float(d.x), float(d.y), float(d.z), 1.0f});
            }
    return t;
}

std::vector<float> sample(Device &dev, const Cube &cube, Filter filter, const std::vector<float> &queries)
{
    const std::size_t n = queries.size() / 4;
    Buffer in(dev, queries.size() * 4), out(dev, queries.size() * 4);
    in.upload(queries);
    Kernel::Layout layout;
    layout.sampled = 1;
    layout.read_buffers = 1;
    layout.buffers = 1;
    layout.threads_x = 64;
    layout.threads_y = 1;
    Kernel k(dev, "test_sample", layout);
    Bindings b;
    b.sampled = {{&cube, filter}};
    b.read_buffers = {&in};
    b.buffers = {&out};
    k.run_items(b, n);
    return out.read<float>();
}

void buffers(Device &dev)
{
    std::vector<uint32_t> v(1000);
    for (std::size_t i = 0; i < v.size(); ++i)
        v[i] = static_cast<uint32_t>(i * 2654435761u);
    Buffer b(dev, v.size() * 4);
    b.upload(v);
    CHECK(b.read<uint32_t>() == v);
}

void warped_sampling(Device &dev)
{
    const int size = 32;
    Cube cube(dev, size, Format::RGBA32F);
    cube.write(direction_texels(size));
    CHECK(cube.read() == direction_texels(size));

    // Nearest, at texel centres: exactly that texel.
    std::mt19937 rng(3);
    std::vector<float> q;
    std::vector<Vec3> want;
    for (int k = 0; k < 500; ++k) {
        int f = int(rng() % 6), i = int(rng() % size), j = int(rng() % size);
        Vec3 d = cube_texel_direction(f, i, j, size);
        q.insert(q.end(), {float(d.x), float(d.y), float(d.z), 0.0f});
        want.push_back(d);
    }
    std::vector<float> r = sample(dev, cube, Filter::Nearest, q);
    for (std::size_t k = 0; k < want.size(); ++k) {
        CHECK_NEAR(r[4 * k], want[k].x, 1e-6);
        CHECK_NEAR(r[4 * k + 1], want[k].y, 1e-6);
        CHECK_NEAR(r[4 * k + 2], want[k].z, 1e-6);
    }

    // Linear, anywhere, edges and corners included: the interpolated direction
    // stays within a small part of a texel of the true one.
    q.clear();
    want.clear();
    std::normal_distribution<double> n;
    for (int k = 0; k < 4000; ++k) {
        Vec3 d{n(rng), n(rng), n(rng)};
        if (k % 4 == 0)
            d.x = d.x > 0 ? std::fabs(d.y) : -std::fabs(d.y);   // on an edge
        if (k % 50 == 0)
            d = {1, k % 100 ? 1.0 : -1.0, 1};                  // on a corner
        double len = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
        d = {d.x / len, d.y / len, d.z / len};
        q.insert(q.end(), {float(d.x), float(d.y), float(d.z), 0.0f});
        want.push_back(d);
    }
    r = sample(dev, cube, Filter::Linear, q);
    const double texel = (PI / 2) / size;
    // Worst error by where the sample falls: inside a face, within a texel of
    // an edge, within a texel of a corner.
    double worst[3] = {0, 0, 0};
    for (std::size_t k = 0; k < want.size(); ++k) {
        double x = r[4 * k], y = r[4 * k + 1], z = r[4 * k + 2];
        double len = std::sqrt(x * x + y * y + z * z);
        double c = (x * want[k].x + y * want[k].y + z * want[k].z) / len;
        FacePoint p = cube_face_point(want[k]);
        bool near_a = std::fabs(p.a) > 1 - 2.0 / size, near_b = std::fabs(p.b) > 1 - 2.0 / size;
        int where = near_a && near_b ? 2 : near_a || near_b ? 1 : 0;
        worst[where] = std::fmax(worst[where], std::acos(std::fmin(1.0, c)) / texel);
    }
    std::fprintf(stderr, "gpu: linear sampling's worst error, in texels: inside %.4f, edges %.4f, corners %.4f\n",
                 worst[0], worst[1], worst[2]);
    // Inside a face, bilinear filtering is exact to well under a hundredth of a
    // texel. Near an edge it blends texels from two faces whose centres sit
    // half a texel in from the edge, and each face's coordinate lines bend
    // toward its own centre, so the blend lands a little off along the edge:
    // up to about a quarter of a texel, worst toward the corners. Any cube grid
    // does this, plain cube maps included; it is not the warp or the sampler.
    CHECK(worst[0] < 0.01);
    CHECK(worst[1] < 0.25);
    CHECK(worst[2] < 0.25);
}

void mips(Device &dev)
{
    const int size = 16;
    Cube cube(dev, size, Format::RGBA32F, 3);
    cube.write(std::vector<float>(std::size_t(6) * size * size * 4, 0.5f));
    cube.generate_mips();
    for (float v : cube.read(2))
        CHECK_NEAR(v, 0.5, 1e-6);
    std::vector<float> r = sample(dev, cube, Filter::Linear, {0.3f, -0.8f, 0.2f, 1.5f});
    CHECK_NEAR(r[0], 0.5, 1e-6);
}

}   // namespace

int main()
{
    std::unique_ptr<Device> dev;
    try {
        dev = Device::create_headless();
    } catch (const GpuError &e) {
        std::fprintf(stderr, "gpu: skipped, %s\n", e.what());
        return 77;
    }
    buffers(*dev);
    warped_sampling(*dev);
    mips(*dev);
    return test_result("gpu");
}
