#include "core/gltf.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iomanip>
#include <sstream>

#include "core/cube.hpp"
#include "core/derive.hpp"
#include "core/outputs.hpp"
#include "core/png.hpp"

namespace ecumene {

namespace {

constexpr double PI = 3.14159265358979323846;
constexpr int AROUND = 192, DOWN = 96;   // the sphere's quads; its outline is within 0.02 % of round
// How far up the layers stand, in planet radii: enough that no renderer's depth
// buffer confuses them, and near enough that a cloud's shadow falls beside it.
constexpr double CLOUDS_AT = 1.004, AIR_AT = 1.008;

double srgb(double v)
{
    v = std::clamp(v, 0.0, 1.0);
    return v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - 0.055;
}

uint8_t byte(double v) { return uint8_t(std::lround(std::clamp(v, 0.0, 1.0) * 255)); }

// The file as it grows: buffer views, accessors, images and the rest, as JSON
// lists beside the binary they point into.
struct Glb {
    std::vector<uint8_t> bin;
    std::vector<std::string> views, accessors, images, materials, meshes, nodes;
    bool coat = false, film = false, strength = false;

    int view(const void *data, std::size_t bytes, int target)
    {
        while (bin.size() % 4)
            bin.push_back(0);
        std::ostringstream o;
        o << "{\"buffer\": 0, \"byteOffset\": " << bin.size() << ", \"byteLength\": " << bytes;
        if (target)
            o << ", \"target\": " << target;
        o << "}";
        const auto *p = static_cast<const uint8_t *>(data);
        bin.insert(bin.end(), p, p + bytes);
        views.push_back(o.str());
        return int(views.size()) - 1;
    }
    int floats(const std::vector<float> &v, int width, const std::string &bounds = "")
    {
        std::ostringstream o;
        o << "{\"bufferView\": " << view(v.data(), v.size() * 4, 34962) << ", \"componentType\": 5126, \"count\": " << v.size() / std::size_t(width)
          << ", \"type\": \"VEC" << width << "\"" << bounds << "}";
        accessors.push_back(o.str());
        return int(accessors.size()) - 1;
    }
    int indices(const std::vector<uint32_t> &v)
    {
        std::ostringstream o;
        o << "{\"bufferView\": " << view(v.data(), v.size() * 4, 34963) << ", \"componentType\": 5125, \"count\": " << v.size() << ", \"type\": \"SCALAR\"}";
        accessors.push_back(o.str());
        return int(accessors.size()) - 1;
    }
    int image(int w, int h, int channels, const std::vector<uint8_t> &px)
    {
        const std::vector<uint8_t> png = encode_png8(w, h, channels, px);
        images.push_back("{\"mimeType\": \"image/png\", \"bufferView\": " + std::to_string(view(png.data(), png.size(), 0)) + "}");
        return int(images.size()) - 1;
    }
    void add(const std::string &name, const std::string &primitive, const std::string &material)
    {
        materials.push_back("{\"name\": \"" + name + "\", " + material + "}");
        meshes.push_back("{\"name\": \"" + name + "\", \"primitives\": [{" + primitive + ", \"material\": " + std::to_string(materials.size() - 1) + "}]}");
        nodes.push_back("{\"name\": \"" + name + "\", \"mesh\": " + std::to_string(meshes.size() - 1) + "}");
    }
};

std::string tex(int i) { return "{\"index\": " + std::to_string(i) + "}"; }

// A sphere whose texture coordinates are longitude and latitude, and whose
// tangents point east, as the normal maps' own frame does.
std::string sphere(Glb &g, double r)
{
    std::vector<float> at, up, east, uv;
    std::vector<uint32_t> tri;
    for (int j = 0; j <= DOWN; j++)
        for (int i = 0; i <= AROUND; i++) {
            const double lat = PI / 2 - PI * j / DOWN, lon = -PI + 2 * PI * i / AROUND;
            const Vec3 d = direction_from_lat_lon(lat, lon), e = direction_from_lat_lon(0, lon + PI / 2);
            at.insert(at.end(), {float(r * d.x), float(r * d.y), float(r * d.z)});
            up.insert(up.end(), {float(d.x), float(d.y), float(d.z)});
            east.insert(east.end(), {float(e.x), float(e.y), float(e.z), 1.0f});
            uv.insert(uv.end(), {float(i) / AROUND, float(j) / DOWN});
        }
    for (uint32_t j = 0; j < DOWN; j++)
        for (uint32_t i = 0; i < AROUND; i++) {
            const uint32_t a = j * (AROUND + 1) + i, b = a + AROUND + 1;
            if (j > 0)
                tri.insert(tri.end(), {a, b, a + 1});
            if (j < DOWN - 1)
                tri.insert(tri.end(), {a + 1, b, b + 1});
        }
    std::ostringstream o, box;
    box << ", \"min\": [" << -r << ", " << -r << ", " << -r << "], \"max\": [" << r << ", " << r << ", " << r << "]";
    o << "\"attributes\": {\"POSITION\": " << g.floats(at, 3, box.str());
    o << ", \"NORMAL\": " << g.floats(up, 3);
    o << ", \"TANGENT\": " << g.floats(east, 4);
    o << ", \"TEXCOORD_0\": " << g.floats(uv, 2);
    o << "}, \"indices\": " << g.indices(tri);
    return o.str();
}

// A flat ring in the equator's plane, both faces; the texture runs outward in u, round in v.
std::string disc(Glb &g, double inner, double outer)
{
    std::vector<float> at, up, uv;
    std::vector<uint32_t> tri;
    const uint32_t n = 256;
    for (uint32_t i = 0; i <= n; i++)
        for (int k = 0; k < 2; k++) {
            const Vec3 d = direction_from_lat_lon(0, -PI + 2 * PI * i / n);
            const double r = k ? outer : inner;
            at.insert(at.end(), {float(r * d.x), 0, float(r * d.z)});
            up.insert(up.end(), {0, 1, 0});
            uv.insert(uv.end(), {float(k), float(i) / float(n)});
        }
    for (uint32_t i = 0; i < n; i++)
        tri.insert(tri.end(), {2 * i, 2 * i + 1, 2 * i + 2, 2 * i + 2, 2 * i + 1, 2 * i + 3});
    std::ostringstream o, box;
    box << ", \"min\": [" << -outer << ", 0, " << -outer << "], \"max\": [" << outer << ", 0, " << outer << "]";
    o << "\"attributes\": {\"POSITION\": " << g.floats(at, 3, box.str());
    o << ", \"NORMAL\": " << g.floats(up, 3);
    o << ", \"TEXCOORD_0\": " << g.floats(uv, 2);
    o << "}, \"indices\": " << g.indices(tri);
    return o.str();
}

// A map as an image of the file; `pixel` turns a texel's four floats into bytes (and is told its place).
template <class F> int picture(Glb &g, const std::vector<float> &map, int size, int channels, F &&pixel)
{
    const int w = 4 * size, h = 2 * size;
    const std::vector<float> wide = equirect_of(map, size, w, h);
    std::vector<uint8_t> px(std::size_t(w) * std::size_t(h * channels));
    for (std::size_t t = 0; t < wide.size() / 4; t++)
        pixel(&wide[t * 4], &px[t * std::size_t(channels)], int(t) % w, int(t) / w);
    return g.image(w, h, channels, px);
}

int normals(Glb &g, const std::vector<float> &map, int size)
{
    return picture(g, map, size, 3, [](const float *v, uint8_t *o, int x, int y) {
        const double len = std::max(std::sqrt(double(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])), 1e-6);   // resampling shortens them
        const double n[3] = {v[0] / len, v[1] / len, v[2] / len};
        normal_bytes(n, x, y, o);
    });
}

// Emission over its brightest channel, and that brightness as the extension's.
void emission(Glb &g, const std::vector<float> &map, int size, std::ostringstream &m, std::string &extensions)
{
    double top = 0;
    for (std::size_t t = 0; t < map.size(); t += 4)
        top = std::max({top, double(map[t]), double(map[t + 1]), double(map[t + 2])});
    if (top <= 0)
        return;
    const int i = picture(g, map, size, 3, [top](const float *v, uint8_t *o, int, int) {
        for (int c = 0; c < 3; c++)
            o[c] = byte(srgb(v[c] / top));
    });
    m << ", \"emissiveFactor\": [1, 1, 1], \"emissiveTexture\": " << tex(i);
    std::ostringstream s;
    s << (extensions.empty() ? "" : ", ") << "\"KHR_materials_emissive_strength\": {\"emissiveStrength\": " << top << "}";
    extensions += s.str();
    g.strength = true;
}

std::string joined(const std::vector<std::string> &v)
{
    std::string s;
    for (const std::string &x : v)
        s += (s.empty() ? "" : ",\n    ") + x;
    return s;
}

std::string quoted(const std::string &s)
{
    std::string o = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\')
            o += '\\';
        o += c;
    }
    return o + "\"";
}

}   // namespace

std::vector<uint8_t> make_glb(const World &world, const BakedWorld &b)
{
    Glb g;
    {
        std::ostringstream m;
        std::string ext;
        const int colour = picture(g, b.albedo, b.size, 3, [](const float *v, uint8_t *o, int, int) {
            for (int c = 0; c < 3; c++)
                o[c] = byte(srgb(v[c]));
        });
        const int orm = picture(g, b.orm, b.size, 3, [](const float *v, uint8_t *o, int, int) {
            for (int c = 0; c < 3; c++)
                o[c] = byte(v[c]);
        });
        m << "\"pbrMetallicRoughness\": {\"baseColorTexture\": " << tex(colour) << ", \"metallicRoughnessTexture\": " << tex(orm)
          << "}, \"occlusionTexture\": " << tex(orm) << ", \"normalTexture\": " << tex(normals(g, b.normal, b.size));
        if (!b.emission.empty())
            emission(g, b.emission, b.size, m, ext);
        if (!b.coat.empty()) {
            bool film = false, coat = false;
            for (std::size_t t = 0; t < b.coat.size(); t += 4)
                coat = coat || b.coat[t] > 0.01f, film = film || b.coat[t + 2] > 0.01f;
            if (coat) {
                const std::string t = tex(picture(g, b.coat, b.size, 3, [](const float *v, uint8_t *o, int, int) {
                    o[0] = byte(v[0]), o[1] = byte(v[1]), o[2] = 0;
                }));
                ext += (ext.empty() ? "" : ", ") + std::string("\"KHR_materials_clearcoat\": {\"clearcoatFactor\": 1, \"clearcoatTexture\": ") + t +
                       ", \"clearcoatRoughnessFactor\": 1, \"clearcoatRoughnessTexture\": " + t + "}";
                g.coat = true;
            }
            if (film) {
                const std::string t = tex(picture(g, b.coat, b.size, 3, [](const float *v, uint8_t *o, int, int) {
                    o[0] = byte(v[2]), o[1] = byte(v[3]), o[2] = 0;
                }));
                ext += (ext.empty() ? "" : ", ") + std::string("\"KHR_materials_iridescence\": {\"iridescenceFactor\": 1, \"iridescenceIor\": 1.33, \"iridescenceTexture\": ") + t +
                       ", \"iridescenceThicknessMinimum\": 0, \"iridescenceThicknessMaximum\": 1000, \"iridescenceThicknessTexture\": " + t + "}";
                g.film = true;
            }
        }
        if (!ext.empty())
            m << ", \"extensions\": {" << ext << "}";
        g.add("ground", sphere(g, 1), m.str());
    }
    // A layer over the ground: its colour, and in alpha how much of it is seen.
    auto shell = [&](const char *name, double r, const std::vector<float> &rgba, int size, const BakedWorld *from) {
        std::ostringstream m;
        std::string ext;
        const int i = picture(g, rgba, size, 4, [](const float *v, uint8_t *o, int, int) {
            for (int c = 0; c < 3; c++)
                o[c] = byte(srgb(v[c]));
            o[3] = byte(v[3]);
        });
        m << "\"alphaMode\": \"BLEND\", \"pbrMetallicRoughness\": {\"baseColorTexture\": " << tex(i) << ", \"metallicFactor\": 0, \"roughnessFactor\": 1}";
        if (from) {
            m << ", \"normalTexture\": " << tex(normals(g, from->normal, size));
            if (!from->emission.empty())
                emission(g, from->emission, size, m, ext);
        }
        if (!ext.empty())
            m << ", \"extensions\": {" << ext << "}";
        g.add(name, sphere(g, r), m.str());
    };
    if (!b.clouds.empty())
        shell("clouds", CLOUDS_AT, b.clouds, b.size, nullptr);
    if (b.air) {
        std::vector<float> rgba = b.air->albedo;
        for (std::size_t t = 0; t < rgba.size(); t += 4) {
            if (!b.air->clouds.empty())
                for (std::size_t c = 0; c < 3; c++)
                    rgba[t + c] += (b.air->clouds[t + c] - rgba[t + c]) * b.air->clouds[t + 3];
            rgba[t + 3] = float(b.air_cover);
        }
        shell("air", AIR_AT, rgba, b.air->size, b.air.get());
    }
    if (b.ring.size > 0) {
        const int i = g.image(b.ring.size, b.ring.size, 4, std::vector<uint8_t>(b.ring.rgba.begin(), b.ring.rgba.end()));
        g.add("ring", disc(g, b.ring.window_inner, b.ring.window_outer),
              "\"alphaMode\": \"BLEND\", \"doubleSided\": true, \"pbrMetallicRoughness\": {\"baseColorTexture\": " + tex(i) +
                  ", \"metallicFactor\": 0, \"roughnessFactor\": 1}");
    }

    std::ostringstream j;
    j << std::setprecision(8);
    j << "{\n  \"asset\": {\"version\": \"2.0\", \"generator\": \"ecumene " << ECUMENE_VERSION << "\"},\n";
    std::string used;
    for (const auto &[on, name] : {std::pair<bool, const char *>{g.coat, "KHR_materials_clearcoat"}, {g.film, "KHR_materials_iridescence"},
                                   {g.strength, "KHR_materials_emissive_strength"}})
        if (on)
            used += (used.empty() ? "\"" : ", \"") + std::string(name) + "\"";
    if (!used.empty())
        j << "  \"extensionsUsed\": [" << used << "],\n";
    j << "  \"scene\": 0,\n  \"scenes\": [{\"name\": " << quoted(world.name) << ", \"nodes\": [";
    for (std::size_t i = 0; i < g.nodes.size(); i++)
        j << (i ? ", " : "") << i;
    j << "], \"extras\": {\"radius_km\": " << physical(world, "body.radius_km") << "}}],\n";
    j << "  \"nodes\": [\n    " << joined(g.nodes) << "],\n  \"meshes\": [\n    " << joined(g.meshes) << "],\n  \"materials\": [\n    " << joined(g.materials)
      << "],\n  \"textures\": [";
    for (std::size_t i = 0; i < g.images.size(); i++)
        j << (i ? ", " : "") << "{\"sampler\": 0, \"source\": " << i << "}";
    // Round the globe the pictures wrap; at the poles they end.
    j << "],\n  \"samplers\": [{\"magFilter\": 9729, \"minFilter\": 9987, \"wrapS\": 10497, \"wrapT\": 33071}],\n  \"images\": [\n    " << joined(g.images)
      << "],\n  \"accessors\": [\n    " << joined(g.accessors) << "],\n  \"bufferViews\": [\n    " << joined(g.views) << "],\n";
    while (g.bin.size() % 4)
        g.bin.push_back(0);
    j << "  \"buffers\": [{\"byteLength\": " << g.bin.size() << "}]\n}";
    std::string json = j.str();
    while (json.size() % 4)
        json += ' ';

    std::vector<uint8_t> out;
    out.reserve(28 + json.size() + g.bin.size());
    auto put = [&](uint32_t v) {
        uint8_t p[4];
        std::memcpy(p, &v, 4);
        out.insert(out.end(), p, p + 4);
    };
    put(0x46546C67), put(2), put(uint32_t(28 + json.size() + g.bin.size()));
    put(uint32_t(json.size())), put(0x4E4F534A);
    out.insert(out.end(), json.begin(), json.end());
    put(uint32_t(g.bin.size())), put(0x004E4942);
    out.insert(out.end(), g.bin.begin(), g.bin.end());
    return out;
}

}   // namespace ecumene
