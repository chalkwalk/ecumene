// The empty bake on a real GPU (or llvmpipe): the GPU's cube sphere agrees
// with the CPU's, every map holds what it should, and every file is written.
// Skipped (77) when no GPU device can be made.

#include <fstream>
#include <iterator>
#include <cmath>
#include <filesystem>

#include "check.hpp"
#include "core/bake.hpp"
#include "core/cube.hpp"
#include "core/outputs.hpp"
#include "core/png.hpp"
#include "core/profile.hpp"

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

    // gentle_slopes_kept: slopes under 8 bits' step come out right over a few texels,
    // and level ground has no grain.
    for (const double tilt : {0.0005, 0.002, -0.003, 0.05}) {
        const double at[3] = {tilt, -tilt, std::sqrt(1 - 2 * tilt * tilt)};
        double sum[2] = {0, 0};
        for (int y = 0; y < 16; y++)
            for (int x = 0; x < 16; x++) {
                uint8_t px[3];
                normal_bytes(at, x + 37, y + 91, px);
                sum[0] += px[0] / 127.5 - 1, sum[1] += px[1] / 127.5 - 1;
                CHECK(px[2] >= 253);
            }
        CHECK(std::abs(sum[0] / 256 - tilt) < 0.0005 && std::abs(sum[1] / 256 + tilt) < 0.0005);
    }
    for (int x = 0; x < 64; x++) {
        const double flat[3] = {0, 0, 1};
        uint8_t px[3];
        normal_bytes(flat, x, 3 * x, px);
        CHECK(px[0] == 128 && px[1] == 128 && px[2] == 255);
    }

    // glow_16_bits: a glow 20000 times fainter than the brightest beside it still
    // shows (8 bits lost it), and the description says how it is held.
    {
        BakedWorld lit = b;
        lit.emission.assign(texels * 4, 20.0f / 20000);
        lit.emission[0] = lit.emission[1] = lit.emission[2] = 20;
        lit.emission_max = 20;
        write_world(world, lit, opt);
        auto bytes = [](const std::filesystem::path &p) {
            std::ifstream f(p, std::ios::binary);
            return std::string(std::istreambuf_iterator<char>(f), {});
        };
        const std::string png = bytes(dir / (world.name + "_emission_px.png")), json = bytes(dir / (world.name + "_world.json"));
        CHECK(png.size() > 26 && png[24] == 16 && png[25] == 2);
        CHECK(json.find("\"emission\": {\"encoding\": \"srgb\", \"bits\": 16") != std::string::npos);
        BakedWorld dark = lit;
        for (std::size_t i = 4; i < dark.emission.size(); i++)
            dark.emission[i] = 0;
        write_world(world, dark, opt);
        CHECK(bytes(dir / (world.name + "_emission_px.png")) != png);
        std::filesystem::remove_all(dir);
    }

    // An export profile: its names, its maps, and what it can't use folded in.
    {
        const ExportProfile p = parse_profile("files = \"{world}/T_{map}{face}\"\nnormal_y = \"down\"\n"
                                              "faces = [\"0\", \"1\", \"2\", \"3\", \"4\", \"5\"]\n"
                                              "[maps]\nalbedo = \"BaseColor\"\nnormal = \"Normal\"\n", "test");
        BakedWorld cloudy = b;
        cloudy.clouds.assign(texels * 4, 0.0f), cloudy.emission.assign(texels * 4, 1.0f);
        cloudy.clouds[0] = cloudy.clouds[1] = cloudy.clouds[2] = 0.75f, cloudy.clouds[3] = 0.5f;
        cloudy.normal[4] = 0, cloudy.normal[5] = 0.6f, cloudy.normal[6] = 0.8f;
        std::vector<std::string> left;
        const BakedWorld f = fold(cloudy, p, left);
        CHECK_NEAR(f.albedo[0], 0.5, 1e-6);    // half cloud over 0.25
        CHECK_NEAR(f.albedo[4], 0.25, 1e-6);   // clear beside it
        CHECK_NEAR(f.normal[5], -0.6, 1e-6);
        CHECK(f.clouds.empty() && f.height.empty() && f.emission.empty() && f.orm.empty());
        CHECK(left == std::vector<std::string>({"emission", "orm"}));
        OutputOptions to;
        to.dir = dir.string(), to.profile = &p;
        const auto out = write_world(world, cloudy, to);
        CHECK(out.size() == 2 * 6 + 1);
        CHECK(std::filesystem::exists(dir / world.name / "T_BaseColor0.png") && std::filesystem::exists(dir / world.name / "T_Normal5.png"));
        std::filesystem::remove_all(dir);
        for (const char *bad : {"files = \"{map}\"", "layout = \"dice\"", "colour = 1", "[maps]\nalbdo = \"x\"", "[maps]\nalbedo = \"x\"\norm = \"x\"",
                                "faces = [\"a\", \"a\", \"b\", \"c\", \"d\", \"e\"]"}) {
            bool threw = false;
            try {
                parse_profile(bad, "bad");
            } catch (const WorldError &) {
                threw = true;
            }
            CHECK(threw);
        }
    }

    return test_result("bake");
}
