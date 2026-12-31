#include "core/outputs.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>

#include "core/air.hpp"
#include "core/bake.hpp"
#include "core/conditions.hpp"
#include "core/cube.hpp"
#include "core/derive.hpp"
#include "core/detail.hpp"
#include "core/glow.hpp"
#include "core/png.hpp"
#include "core/profile.hpp"
#include "core/star.hpp"
#include "rock/rocky.hpp"
#include "tinyexr.h"

namespace ecumene {

namespace {

enum class Encoding { Srgb8, Srgb16, Linear8, Linear16 };

struct MapSpec {
    const char *name;
    const std::vector<float> BakedWorld::*data;
    int channels;   // channels written
    Encoding encoding;
};

const MapSpec MAPS[] = {
    {"albedo", &BakedWorld::albedo, 3, Encoding::Srgb8},
    {"normal", &BakedWorld::normal, 3, Encoding::Linear8},
    {"height", &BakedWorld::height, 1, Encoding::Linear16},
    {"orm", &BakedWorld::orm, 3, Encoding::Linear8},
    {"coat", &BakedWorld::coat, 4, Encoding::Linear8},       // only where something is glossy: clear coat, its roughness, film, its thickness
    {"clouds", &BakedWorld::clouds, 4, Encoding::Linear8},   // only if baked
    // Only if baked; PNG over its scale. 16 bits: a dim glow beside a bright one
    // has hardly any of 8 bits' steps, and shows them as outlines or dots.
    {"emission", &BakedWorld::emission, 3, Encoding::Srgb16},
    {"detail_mask", &BakedWorld::detail, 4, Encoding::Linear8},    // rocky worlds: rock, soil, ice, grass
    {"detail_mask2", &BakedWorld::detail2, 4, Encoding::Linear8},  // rocky worlds: forest, water, clearcoat, the rock's share in beds
    {"state", &BakedWorld::state, 3, Encoding::Srgb8},   // only with --state: the rock's kind and its age
};

double clamp01(double v) { return std::min(1.0, std::max(0.0, v)); }

double srgb_encode(double v)
{
    v = clamp01(v);
    return v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1.0 / 2.4) - 0.055;
}

// A PNG stores emission over its brightest channel (the EXR stores it as it
// is), and _world.json gives that scale.
double emission_scale(const BakedWorld &b) { return b.emission_max > 0 ? b.emission_max : 1.0; }

// One value of a texel as stored: normals from [-1, 1] to [0, 1]; height from
// metres to [0, 1] over the world's height range.
double stored(const MapSpec &m, const BakedWorld &b, const float *texel, int c)
{
    double v = texel[c];
    if (m.data == &BakedWorld::normal)
        return v * 0.5 + 0.5;
    if (m.data == &BakedWorld::emission)
        return v / emission_scale(b);
    if (m.data == &BakedWorld::height) {
        double span = b.height_max_m - b.height_min_m;
        return span > 0 ? (v - b.height_min_m) / span : 0.0;
    }
    return v;
}

void write_png_image(const std::string &path, const MapSpec &m, const BakedWorld &b, int width, int height,
                     const std::vector<float> &texels)
{
    const std::size_t n = static_cast<std::size_t>(width) * height;
    const bool curved = m.encoding == Encoding::Srgb8 || m.encoding == Encoding::Srgb16;
    auto held = [&](std::size_t i, int c) {
        const double v = stored(m, b, &texels[4 * i], c);
        return curved ? srgb_encode(v) : clamp01(v);
    };
    if (m.encoding == Encoding::Linear16 || m.encoding == Encoding::Srgb16) {
        std::vector<uint16_t> px(n * m.channels);
        for (std::size_t i = 0; i < n; ++i)
            for (int c = 0; c < m.channels; ++c)
                px[i * m.channels + c] = static_cast<uint16_t>(std::lround(held(i, c) * 65535.0));
        write_png16(path, width, height, m.channels, px);
    } else {
        std::vector<uint8_t> px(n * m.channels);
        for (std::size_t i = 0; i < n; ++i) {
            if (m.data == &BakedWorld::normal) {
                const double at[3] = {texels[4 * i], texels[4 * i + 1], texels[4 * i + 2]};
                normal_bytes(at, int(i % std::size_t(width)), int(i / std::size_t(width)), &px[i * 3]);
                continue;
            }
            for (int c = 0; c < m.channels; ++c)
                px[i * m.channels + c] = static_cast<uint8_t>(std::lround(held(i, c) * 255.0));
        }
        write_png8(path, width, height, m.channels, px);
    }
}

// Linear values as they are (normals in [-1, 1], height in metres), half float.
void write_exr_image(const std::string &path, const MapSpec &m, int width, int height,
                     const std::vector<float> &texels)
{
    const std::size_t n = static_cast<std::size_t>(width) * height;
    const int channels = m.channels;
    std::vector<std::vector<float>> planes(channels, std::vector<float>(n));
    for (std::size_t i = 0; i < n; ++i)
        for (int c = 0; c < channels; ++c)
            planes[c][i] = texels[4 * i + c];

    // OpenEXR orders channels by name: B, G, R; a single channel is Y.
    static const char *rgb_names[] = {"B", "G", "R"}, *rgba_names[] = {"A", "B", "G", "R"};
    std::vector<float *> ptrs(channels);
    std::vector<EXRChannelInfo> info(channels);
    std::vector<int> pixel_types(channels, TINYEXR_PIXELTYPE_FLOAT), stored_types(channels, TINYEXR_PIXELTYPE_HALF);
    for (int c = 0; c < channels; ++c) {
        int src = channels == 1 ? 0 : channels == 4 ? (c == 0 ? 3 : 3 - c) : channels - 1 - c;
        ptrs[c] = planes[src].data();
        std::snprintf(info[c].name, sizeof info[c].name, "%s",
                      channels == 1 ? "Y" : channels == 4 ? rgba_names[c] : rgb_names[c]);
    }

    EXRImage image;
    InitEXRImage(&image);
    image.num_channels = channels;
    image.images = reinterpret_cast<unsigned char **>(ptrs.data());
    image.width = width;
    image.height = height;
    EXRHeader header;
    InitEXRHeader(&header);
    header.num_channels = channels;
    header.channels = info.data();
    header.pixel_types = pixel_types.data();
    header.requested_pixel_types = stored_types.data();
    header.compression_type = TINYEXR_COMPRESSIONTYPE_ZIP;
    const char *err = nullptr;
    if (SaveEXRImageToFile(&image, &header, path.c_str(), &err) != TINYEXR_SUCCESS) {
        std::string what = err ? err : "unknown error";
        FreeEXRErrorMessage(err);
        throw std::runtime_error("cannot write " + path + ": " + what);
    }
}

// One face as a game's cube map sampler expects it: unwarped, so each texel is
// resampled from the world's equi-angular faces. With `warped`, the face as
// baked, for tools that read Ecumene's own layout.
std::vector<float> face_of(const std::vector<float> &map, int size, int face, bool warped)
{
    const std::size_t per_face = static_cast<std::size_t>(size) * size * 4;
    if (warped)
        return {map.begin() + static_cast<std::ptrdiff_t>(per_face * face),
                map.begin() + static_cast<std::ptrdiff_t>(per_face * (face + 1))};
    std::vector<float> out(per_face);
    for (int j = 0; j < size; ++j)
        for (int i = 0; i < size; ++i) {
            Vec3 d = cube_map_texel_direction(face, i, j, size);
            sample_map(map, size, d.x, d.y, d.z, &out[(static_cast<std::size_t>(j) * size + i) * 4]);
        }
    return out;
}

}   // namespace

std::vector<float> equirect_of(const std::vector<float> &map, int size, int width, int height)
{
    std::vector<float> out(static_cast<std::size_t>(width) * height * 4);
    const double pi = 3.14159265358979323846;
    for (int y = 0; y < height; ++y) {
        double lat = pi / 2 - pi * (y + 0.5) / height;
        for (int x = 0; x < width; ++x) {
            double lon = -pi + 2 * pi * (x + 0.5) / width;
            Vec3 d = direction_from_lat_lon(lat, lon);
            sample_map(map, size, d.x, d.y, d.z, &out[(static_cast<std::size_t>(y) * width + x) * 4]);
        }
    }
    return out;
}

namespace {

// The faces as one image, 4 x 3 with +Z in the middle: +Y over it, -Y under it,
// -X to its left, +X and -Z to its right; black where there is no face.
std::vector<float> cross_of(const std::vector<float> &map, int size)
{
    const std::size_t n = std::size_t(size);
    static const std::size_t col[] = {2, 0, 1, 1, 1, 3}, row[] = {1, 1, 0, 2, 1, 1};
    std::vector<float> out(4 * n * 3 * n * 4, 0.0f);
    for (int f = 0; f < CUBE_FACES; f++) {
        const std::vector<float> face = face_of(map, size, f, false);
        for (std::size_t y = 0; y < n; y++)
            std::copy_n(&face[y * n * 4], n * 4, &out[((row[f] * n + y) * 4 * n + col[f] * n) * 4]);
    }
    return out;
}

std::string json_escape(const std::string &s)
{
    std::string o;
    for (char ch : s) {
        if (ch == '"' || ch == '\\')
            o += '\\';
        o += ch;
    }
    return o;
}

}   // namespace

void sample_map(const std::vector<float> &map, int size, double x, double y, double z, float out[4])
{
    FacePoint p = cube_face_point({x, y, z});
    // Texel-centre coordinates on the face, clamped to it: across an edge the
    // sample is the edge texel's, which is close enough for previews.
    double u = std::min(size - 1.0, std::max(0.0, (p.a + 1) * 0.5 * size - 0.5));
    double v = std::min(size - 1.0, std::max(0.0, (p.b + 1) * 0.5 * size - 0.5));
    int i0 = static_cast<int>(u), j0 = static_cast<int>(v);
    int i1 = std::min(i0 + 1, size - 1), j1 = std::min(j0 + 1, size - 1);
    double fu = u - i0, fv = v - j0;
    auto at = [&](int i, int j, int c) {
        return map[((static_cast<std::size_t>(p.face) * size + j) * size + i) * 4 + c];
    };
    for (int c = 0; c < 4; ++c)
        out[c] = static_cast<float>((at(i0, j0, c) * (1 - fu) + at(i1, j0, c) * fu) * (1 - fv) +
                                    (at(i0, j1, c) * (1 - fu) + at(i1, j1, c) * fu) * fv);
}

namespace {

// What a game needs to place, light and simulate the world (docs/conventions.md,
// The world's description): everything the bake used, set or derived.
std::string describe(const World &world, const BakedWorld &b)
{
    std::ostringstream j;
    j << std::setprecision(6);
    const bool rocky = is_rocky(world), giant = is_giant(world);
    j << "  \"kind\": \"" << (rocky ? "rocky" : giant ? "giant" : "empty") << "\",\n";
    if (!rocky && !giant)
        return j.str();
    auto flag = [](bool v) { return v ? "true" : "false"; };
    // JSON has no infinity: a locked world has no solar day.
    auto num = [](double v) {
        std::ostringstream o;
        o << std::setprecision(6);
        if (std::isfinite(v))
            o << v;
        else
            o << "null";
        return o.str();
    };
    const Spin sp = spin(world);
    const Conditions c = conditions(world);
    j << "  \"body\": {\"radius_km\": " << physical(world, "body.radius_km") << ", \"gravity_ms2\": " << surface_gravity(world)
      << ", \"age_gyr\": " << physical(world, "body.age_gyr") << ", \"envelope\": " << envelope_share(world) << "},\n";
    j << "  \"spin\": {\"day_hours\": " << sp.rotation_h << ", \"solar_day_hours\": " << num(c.solar_day_h)
      << ", \"obliquity_deg\": " << sp.obliquity_deg << ", \"year_days\": " << sp.year_days
      << ", \"tidally_locked\": " << flag(sp.locked);
    if (sp.locked)
        j << ", \"star_direction\": [1, 0, 0]";
    j << "},\n";
    const auto type = world.texts.find("star.spectral_type");
    const double star_k = star_temperature_k(type == world.texts.end() ? "" : type->second, "");
    auto light = blackbody_glow(star_k);
    const auto sun = blackbody_glow(5778);
    for (std::size_t k = 0; k < 3; k++)
        light[k] /= sun[k];
    const double top = std::max({light[0], light[1], light[2]});
    j << "  \"star\": {\"insolation\": " << physical(world, "star.insolation") << ", \"temperature_k\": " << star_k
      << ", \"colour_over_sunlight\": [" << light[0] / top << ", " << light[1] / top << ", " << light[2] / top << "]},\n";
    // The mean albedo as seen from space, linear: the surface, under its air.
    double mean[3] = {}, w = 0;
    const std::size_t n = std::size_t(b.size);
    for (std::size_t f = 0, t = 0; f < 6; f++)
        for (std::size_t y = 0; y < n; y++)
            for (std::size_t x = 0; x < n; x++, t++) {
                const double a = cube_texel_solid_angle(int(x), int(y), b.size);
                w += a;
                for (std::size_t k = 0; k < 3; k++)
                    mean[k] += a * ((b.air ? 1 - b.air_cover : 1.0) * b.albedo[t * 4 + k] +
                                    (b.air ? b.air_cover * b.air->albedo[t * 4 + k] : 0.0));
            }
    j << "  \"mean_albedo\": [" << mean[0] / w << ", " << mean[1] / w << ", " << mean[2] / w << "],\n";
    double air_k = c.mean_k;
    if (rocky) {
        j << "  \"surface\": {\"mean_k\": " << c.mean_k << ", \"daily_swing_k\": " << num(c.daily_swing_k)
          << ", \"wind_ms\": " << c.wind_ms << ", \"water_km\": " << physical(world, "composition.water");
        if (const MethaneSea m = methane_sea(world); m.km > 0)
            j << ", \"methane_km\": " << m.km;
        if (const double shift = brine_shift_k(world); shift > 0)
            j << ", \"ammonia\": " << physical(world, "composition.ammonia") << ", \"sea_freezes_k\": " << 273.15 - shift;
        if (b.sea_share > 0)
            j << ", \"sea_level_m\": " << b.sea_level_m << ", \"sea_share\": " << b.sea_share;
        j << "},\n";
    } else {
        const auto d = giant_description(world).values;
        air_k = d.count("temperature") ? d.at("temperature") : 150;
        j << "  \"cloud_tops\": {\"temperature_k\": " << air_k << "},\n";
    }
    const double bar = physical(world, "composition.atmosphere_bar");
    if (!rocky || bar > 0) {
        const Visibility v = surface_visibility(world);
        const auto gas = world.texts.find("composition.atmosphere");
        j << "  \"atmosphere\": {";
        if (rocky)
            j << "\"surface_bar\": " << bar << ", \"optical_depth\": " << v.tau << ", \"haze_share\": " << v.haze_share
              << ", \"surface_seen\": " << v.visible << ", ";
        j << "\"gas\": \"" << (gas == world.texts.end() ? (rocky ? "" : "h2") : json_escape(gas->second))
          << "\", \"molar_mass\": " << air_molar_mass(world) << ", \"scale_height_km\": " << scale_height_km(world, air_k)
          << "},\n";
    }
    // The knobs the bake used, the file's or derived.
    const auto knobs = rocky ? rocky_description(world).values : giant_description(world).values;
    j << "  \"knobs\": {";
    const char *comma = "";
    for (const auto &[k, v] : knobs) {
        j << comma << "\"" << k << "\": " << num(v);
        comma = ", ";
    }
    j << "},\n";
    return j.str();
}

}   // namespace

std::vector<std::string> write_world(const World &given, const BakedWorld &baked, const OutputOptions &asked)
{
    const World world = settled(given);
    const ExportProfile *profile = asked.profile;
    OutputOptions opt = asked;
    std::vector<std::string> left_out;
    BakedWorld folded;
    if (profile) {
        opt.exr = profile->exr, opt.warped = false;
        opt.faces = profile->layout == "faces" || profile->layout == "all";
        opt.equirect = profile->layout == "equirect" || profile->layout == "all";
        folded = fold(baked, *profile, left_out);
    }
    const BakedWorld &b = profile ? folded : baked;
    const bool cross = profile && (profile->layout == "cross" || profile->layout == "all");
    // A map's file name without its extension, by the profile's pattern if there is one.
    auto stem_of = [&](const std::string &map, const std::string &face) {
        if (!profile)
            return world.name + "_" + map + "_" + face;
        std::string s = profile->files;
        const std::pair<const char *, std::string> parts[] = {{"{world}", world.name}, {"{map}", profile->map_name(map)}, {"{face}", face}};
        for (const auto &[tag, text] : parts)
            for (std::size_t at = s.find(tag); at != std::string::npos; at = s.find(tag, at + text.size()))
                s.replace(at, std::char_traits<char>::length(tag), text);
        return s;
    };
    namespace fs = std::filesystem;
    fs::create_directories(opt.dir);
    std::vector<std::string> files;
    auto path_of = [&](const std::string &leaf) {
        const fs::path p = fs::path(opt.dir) / leaf;
        fs::create_directories(p.parent_path());   // a profile's names may hold folders
        return p.string();
    };

    // A layer's maps: NAME_[prefix]MAP_FACE.png (and .exr), equirects and crosses.
    auto write_maps = [&](const BakedWorld &w, const std::string &prefix) {
        for (const MapSpec &m : MAPS) {
            const std::vector<float> &map = w.*(m.data);
            if (map.empty())
                continue;
            auto put = [&](const std::string &face, int wd, int ht, const std::vector<float> &px, bool exr) {
                const std::string stem = stem_of(prefix + m.name, face);
                files.push_back(path_of(stem + ".png"));
                write_png_image(files.back(), m, w, wd, ht, px);
                if (exr) {
                    files.push_back(path_of(stem + ".exr"));
                    write_exr_image(files.back(), m, wd, ht, px);
                }
            };
            for (int f = 0; f < CUBE_FACES && opt.faces; ++f)
                put(profile ? profile->faces[std::size_t(f)] : CUBE_FACE_NAMES[f], w.size, w.size, face_of(map, w.size, f, opt.warped), opt.exr);
            if (opt.equirect)
                put("equirect", 4 * w.size, 2 * w.size, equirect_of(map, w.size, 4 * w.size, 2 * w.size), profile && opt.exr);
            if (cross)
                put("cross", 4 * w.size, 3 * w.size, cross_of(map, w.size), opt.exr);
        }
    };
    write_maps(b, "");
    if (b.air)
        write_maps(*b.air, "air_");

    // Detail tiles, for close range: NAME_detail_MATERIAL_{albedo,normal}.png.
    DetailTiles tiles;
    if (!b.detail.empty() && opt.faces && (!profile || profile->detail_tiles)) {
        auto r = world.numbers.find("body.radius_km");
        const double radius = r == world.numbers.end() ? 6371.0 : r->second;
        // The mask (NAME_detail) weights the ground's materials; the air, if
        // any, is its own layer (air_*), so these are the ground's tiles.
        tiles = make_detail_tiles(world, radius * 1.5707963267948966 / b.size, 1024, DetailSurface::Ground);
        write_detail_tiles(tiles, path_of(world.name + "_"), "_", files);
    }

    if (b.ring.size > 0) {
        files.push_back(path_of(world.name + "_ring.png"));
        write_png8(files.back(), b.ring.size, b.ring.size, 4, b.ring.rgba);
    }

    std::string face_list, seeds, target;
    for (std::size_t f = 0; f < 6; f++)
        face_list += (f ? ", \"" : "\"") + json_escape(profile ? profile->faces[f] : CUBE_FACE_NAMES[f]) + "\"";
    for (const char *part : {"terrain", "craters", "weather"})
        if (part_seed(world, part) != world.seed)
            seeds += (seeds.empty() ? "\"" : ", \"") + std::string(part) + "\": " + std::to_string(part_seed(world, part));
    if (profile) {
        target = "  \"profile\": {\"name\": \"" + json_escape(profile->name) + "\", \"files\": \"" + json_escape(profile->files) +
                 "\", \"layout\": \"" + profile->layout + "\", \"map_names\": {";
        bool first = true;
        for (const MapSpec &m : MAPS)
            if (!(b.*(m.data)).empty()) {
                target += std::string(first ? "\"" : ", \"") + m.name + "\": \"" + json_escape(profile->map_name(m.name)) + "\"";
                first = false;
            }
        target += "}, \"left_out\": [";
        for (std::size_t i = 0; i < left_out.size(); i++)
            target += (i ? ", \"" : "\"") + left_out[i] + "\"";
        target += "]},\n";
    }
    std::ostringstream j;
    j << std::setprecision(9);
    j << "{\n"
      << "  \"generator\": \"ecumene " << ECUMENE_VERSION << "\",\n"
      << "  \"conventions\": 1,\n"
      << "  \"look\": " << world.look << ",\n"
      << "  \"seed\": " << world.seed << ",\n"
      << (seeds.empty() ? "" : "  \"seeds\": {" + seeds + "},\n") << target
      << "  \"name\": \"" << json_escape(world.name) << "\",\n"
      << describe(world, b) << "  \"layout\": \"cube\",\n"
      << "  \"face_size\": " << b.size << ",\n"
      << "  \"faces\": [" << face_list << "],\n"
      << "  \"warp\": \"" << (opt.warped ? "equi-angular" : "none") << "\",\n"
      << "  \"north\": \"+y\",\n"
      << "  \"maps\": {\n"
      << "    \"albedo\": {\"encoding\": \"srgb\", \"channels\": \"rgb\"}";
    if (!b.normal.empty())
        j << ",\n    \"normal\": {\"encoding\": \"linear\", \"channels\": \"xyz\", \"space\": \"tangent-enu\", \"convention\": \""
          << (profile && profile->normal_y_down ? "directx" : "opengl") << "\"}";
    if (!b.height.empty())
        j << ",\n    \"height\": {\"encoding\": \"linear\", \"bits\": 16, \"min_m\": " << b.height_min_m
          << ", \"max_m\": " << b.height_max_m << "}";
    if (!b.orm.empty())
        j << ",\n    \"orm\": {\"encoding\": \"linear\", \"channels\": \"occlusion,roughness,metallic\"}";
    if (!b.coat.empty())
        j << ",\n    \"coat\": {\"encoding\": \"linear\", \"channels\": \"clearcoat,clearcoat_roughness,iridescence,film_thickness\", \"film_unit\": \"micrometres\"}";
    j
      << (b.clouds.empty() ? "" : ",\n    \"clouds\": {\"encoding\": \"linear\", \"channels\": \"rgb,cover\"}")
      << (b.state.empty() ? "" : ",\n    \"state\": {\"encoding\": \"srgb\", \"channels\": \"rock kind as colour, darker the older\", \"for\": \"review\"}")
      << (b.emission.empty()
              ? std::string()
              : ",\n    \"emission\": {\"encoding\": \"srgb\", \"bits\": 16, \"channels\": \"rgb\", \"scale\": " +
                    std::to_string(emission_scale(b)) + ", \"unit\": \"white surface under the Sun at Earth\"}")
      << (tiles.size == 0
              ? std::string()
              : ",\n    \"detail_mask\": {\"encoding\": \"linear\", \"channels\": \"rock,soil,ice,grass\"},\n"
                "    \"detail_mask2\": {\"encoding\": \"linear\", \"channels\": \"forest,water,clearcoat,strata as a share of rock\"},\n"
                "    \"detail_tiles\": {\"size\": " + std::to_string(tiles.size) + ", \"tile_km\": " +
                    std::to_string(tiles.tile_km) +
                    ", \"materials\": [\"rock\", \"soil\", \"ice\", \"grass\", \"forest\", \"water\", \"cloud\", \"strata\"]"
                    ", \"repeats\": [2, 3, 4, 6, 9, 13, 19, 28, 41, 60, 88, 129, 190, 279, 410]"
                    ", \"albedo\": \"base x 2 x rgb (0.5: none); a: roughness likewise\", \"normal\": \"tangent, OpenGL\"}");
    if (b.ring.size > 0)
        j << ",\n    \"ring\": {\"encoding\": \"srgb\", \"channels\": \"rgb,cover\", "
             "\"layout\": \"radius across, azimuth down from -pi\", \"size\": " << b.ring.size
          << ", \"inner_r\": " << b.ring.window_inner << ", \"outer_r\": " << b.ring.window_outer
          << ", \"ring_inner_r\": " << b.ring.inner << ", \"ring_outer_r\": " << b.ring.outer
          << ", \"roche_r\": " << b.ring.roche << ", \"ice\": " << b.ring.ice
          << ", \"unit\": \"planet radii\"}";
    if (b.air) {
        const BakedWorld &air = *b.air;
        j << ",\n    \"air\": {\"layer\": \"over the surface\", \"cover\": " << b.air_cover
          << ", \"files\": \"NAME_air_MAP_FACE\", \"maps\": [\"albedo\", \"normal\", \"orm\""
          << (air.height.empty() ? "" : ", \"height\"") << (air.clouds.empty() ? "" : ", \"clouds\"")
          << (air.emission.empty() ? "" : ", \"emission\"") << "]";
        if (!air.height.empty())
            j << ", \"height_min_m\": " << air.height_min_m << ", \"height_max_m\": " << air.height_max_m;
        if (!air.emission.empty())
            j << ", \"emission_bits\": 16, \"emission_scale\": " << emission_scale(air);
        j << ", \"compose\": \"surface * (1 - cover) + air * cover; the surface's clouds thin by 1 - cover\"}";
    }
    j << "\n"
      << "  }\n"
      << "}\n";
    files.push_back(path_of(world.name + "_world.json"));
    std::ofstream(files.back(), std::ios::binary) << j.str();   // binary: the same bytes on Windows
    return files;
}

}   // namespace ecumene
