// The planet as one .glb file (src/core/gltf.cpp), from maps made by hand: the
// container's sizes add up, each map is there under glTF's name for it, layers
// are shells over the ground, and what a world lacks is not written.

#include <cstdint>
#include <cstring>
#include <memory>
#include <string>

#include "check.hpp"
#include "core/bake.hpp"
#include "core/gltf.hpp"
#include "core/world.hpp"

using namespace ecumene;

namespace {

uint32_t u32(const std::vector<uint8_t> &b, std::size_t at)
{
    uint32_t v;
    std::memcpy(&v, &b[at], 4);
    return v;
}

int count(const std::string &s, const std::string &what)
{
    int n = 0;
    for (std::size_t at = s.find(what); at != std::string::npos; at = s.find(what, at + 1))
        n++;
    return n;
}

std::string json_of(const std::vector<uint8_t> &glb)
{
    CHECK(glb.size() > 28 && glb.size() % 4 == 0);
    CHECK(std::memcmp(glb.data(), "glTF", 4) == 0 && u32(glb, 4) == 2 && u32(glb, 8) == glb.size());
    const uint32_t n = u32(glb, 12);
    CHECK(n % 4 == 0 && std::memcmp(&glb[16], "JSON", 4) == 0);
    const std::size_t bin = 20 + n;
    CHECK(bin + 8 <= glb.size() && std::memcmp(&glb[bin + 4], "BIN\0", 4) == 0 && bin + 8 + u32(glb, bin) == glb.size());
    return std::string(glb.begin() + 20, glb.begin() + 20 + n);
}

BakedWorld plain(int size)
{
    BakedWorld b;
    b.size = size;
    const std::size_t texels = std::size_t(6) * std::size_t(size * size);
    for (std::size_t t = 0; t < texels; t++) {
        b.albedo.insert(b.albedo.end(), {0.2f, 0.3f, 0.4f, 1});
        b.normal.insert(b.normal.end(), {0, 0, 1, 0});
        b.height.insert(b.height.end(), {0, 0, 0, 0});
        b.orm.insert(b.orm.end(), {1, 0.9f, 0, 0});
    }
    return b;
}

}   // namespace

int main()
{
    const World world = parse_world("look = 1\nseed = 7\n[body]\nradius_km = 3000\n", "grey");
    BakedWorld b = plain(16);
    const std::string bare = json_of(make_glb(world, b));
    CHECK(count(bare, "baseColorTexture") == 1 && count(bare, "metallicRoughnessTexture") == 1);
    CHECK(count(bare, "occlusionTexture") == 1 && count(bare, "normalTexture") == 1);
    CHECK(count(bare, "emissiveTexture") == 0 && count(bare, "extensionsUsed") == 0 && count(bare, "\"mesh\"") == 1);
    CHECK(count(bare, "\"mimeType\": \"image/png\"") == 3);

    const std::size_t texels = b.albedo.size();
    b.emission.assign(texels, 2.5f), b.emission_max = 2.5;
    b.clouds.assign(texels, 0.5f);
    b.coat.assign(texels, 0.0f);
    for (std::size_t t = 0; t < texels; t += 4)
        b.coat[t] = 0.6f, b.coat[t + 1] = 0.2f;
    b.air = std::make_shared<BakedWorld>(plain(16));
    b.air_cover = 0.2;
    const std::string full = json_of(make_glb(world, b));
    CHECK(count(full, "\"mesh\"") == 3);   // the ground, its clouds, its air
    CHECK(count(full, "\"alphaMode\": \"BLEND\"") == 2);
    CHECK(count(full, "\"KHR_materials_clearcoat\"") == 2 && count(full, "clearcoatRoughnessTexture") == 1);   // used, and in the material
    CHECK(count(full, "\"emissiveStrength\": 2.5") == 1 && count(full, "emissiveTexture") == 1);
    CHECK(count(full, "KHR_materials_iridescence") == 0);   // no film anywhere
    b.coat[2] = 0.5f, b.coat[3] = 0.4f;
    CHECK(count(json_of(make_glb(world, b)), "iridescenceThicknessTexture") == 1);
    return test_result("gltf");
}
