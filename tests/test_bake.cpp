// The empty bake on a real GPU (or llvmpipe): the GPU's cube sphere agrees
// with the CPU's, every map holds what it should, and every file is written.
// Skipped (77) when no GPU device can be made.

#include <cmath>
#include <filesystem>

#include "check.hpp"
#include "core/bake.hpp"
#include "core/cube.hpp"
#include "core/outputs.hpp"

using namespace ecumene;

int main()
{
    std::unique_ptr<Device> device;
    try {
        device = Device::create_headless();
    } catch (const GpuError &e) {
        std::fprintf(stderr, "bake: skipped, %s\n", e.what());
        return 77;
    }
    std::fprintf(stderr, "bake: on %s (%s)\n", device->name().c_str(), device->driver().c_str());

    World world = parse_world("look = 1\nseed = 7\n", "grey");
    const int size = 48;
    BakedWorld b = bake_world(*device, world, size);
    const std::size_t texels = static_cast<std::size_t>(CUBE_FACES) * size * size;
    CHECK(b.albedo.size() == texels * 4);

    // GPU directions match the CPU's at every texel (float precision).
    double worst = 0;
    for (int f = 0; f < CUBE_FACES; ++f)
        for (int j = 0; j < size; ++j)
            for (int i = 0; i < size; ++i) {
                const float *g = &b.direction[((static_cast<std::size_t>(f) * size + j) * size + i) * 4];
                Vec3 c = cube_texel_direction(f, i, j, size);
                worst = std::fmax(worst, std::fabs(g[0] - c.x) + std::fabs(g[1] - c.y) + std::fabs(g[2] - c.z));
            }
    CHECK(worst < 1e-5);

    for (std::size_t t = 0; t < texels; ++t) {
        CHECK_NEAR(b.albedo[4 * t], 0.25, 1e-6);
        CHECK_NEAR(b.normal[4 * t + 2], 1.0, 1e-6);
        CHECK_NEAR(b.orm[4 * t + 1], 1.0, 1e-6);
        if (g_failures)
            break;
    }

    // Sampling the direction map anywhere gives back about that direction.
    for (int k = 0; k < 200; ++k) {
        Vec3 d = direction_from_lat_lon(std::asin(-1 + 2 * (k + 0.5) / 200), 2.4 * k);
        float s[4];
        sample_map(b.direction, size, d.x, d.y, d.z, s);
        double cosang = (s[0] * d.x + s[1] * d.y + s[2] * d.z) /
                        std::sqrt(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]);
        CHECK(cosang > std::cos(2.0 * 3.14159265 / (2 * size)));   // within about a texel
    }

    auto dir = std::filesystem::temp_directory_path() / "ecumene-test-bake";
    std::filesystem::remove_all(dir);
    OutputOptions opt;
    opt.dir = dir.string();
    auto files = write_world(world, b, opt);
    CHECK(files.size() == 4 * (6 * 2 + 1) + 1);   // 4 maps x (6 faces x PNG+EXR, equirect) + json
    for (const auto &f : files)
        CHECK(std::filesystem::file_size(f) > 0);
    std::filesystem::remove_all(dir);

    return test_result("bake");
}
