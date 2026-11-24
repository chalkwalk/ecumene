#include "core/snis.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>

#include "core/cube.hpp"
#include "core/conditions.hpp"
#include "core/derive.hpp"
#include "core/detail.hpp"
#include "core/outputs.hpp"
#include "core/png.hpp"

namespace ecumene {

namespace {

// A white surface under the Sun at Earth (127,000 lux), in nits: the unit of
// Ecumene's emission map (src/core/glow.hpp) in the lab's.
constexpr double WHITE_IN_SUN_NITS = 127000.0 / 3.14159265358979323846;
// Cloud tops above the ground, km (Earth's ~10 km, which the lab uses).
constexpr double CLOUD_TOP_KM = 10.0;

double dot(const Vec3 &a, const Vec3 &b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 cross(const Vec3 &a, const Vec3 &b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
Vec3 scaled(const Vec3 &a, double s) { return {a.x * s, a.y * s, a.z * s}; }
Vec3 minus(const Vec3 &a, const Vec3 &b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 unit(const Vec3 &a)
{
    double l = std::sqrt(dot(a, a));
    return l > 0 ? scaled(a, 1 / l) : Vec3{0, 0, 1};
}

double clamp01(double v) { return std::min(1.0, std::max(0.0, v)); }
double smooth01(double x)
{
    x = clamp01(x);
    return x * x * (3 - 2 * x);
}
uint8_t byte(double v) { return static_cast<uint8_t>(std::lround(clamp01(v) * 255.0)); }
uint8_t srgb_byte(double v)
{
    v = clamp01(v);
    return byte(v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1.0 / 2.4) - 0.055);
}

// File N's face as an OpenGL cube face: snis_client's load_cubemap_textures()
// passes files 1, 3, 4, 5, 0, 2 as +x, -x, +y, -y, +z, -z.
enum GlFace { PX, NX, PY, NY, PZ, NZ };
constexpr GlFace FILE_FACE[6] = {PZ, PX, NZ, NX, PY, NY};

// The direction an OpenGL cube map gives texel (i, j) of a face, row 0 first
// (the OpenGL specification's table of major axes).
Vec3 gl_direction(GlFace f, int i, int j, int n)
{
    double sc = 2.0 * (i + 0.5) / n - 1, tc = 2.0 * (j + 0.5) / n - 1;
    switch (f) {
    case PX: return unit({1, -tc, -sc});
    case NX: return unit({-1, -tc, sc});
    case PY: return unit({sc, 1, tc});
    case NY: return unit({sc, -1, -tc});
    case PZ: return unit({sc, -tc, 1});
    default: return unit({-sc, -tc, -1});
    }
}

// The game mesh's tangent and bitangent axes on each face of its spherified
// cube (mesh.c, mesh_sample_spherical_cubemap_tangent_and_bitangent), by the
// direction's major axis.
void mesh_axes(const Vec3 &g, Vec3 &t, Vec3 &b)
{
    double ax = std::abs(g.x), ay = std::abs(g.y), az = std::abs(g.z);
    if (az >= ax && az >= ay) {
        t = g.z > 0 ? Vec3{1, 0, 0} : Vec3{-1, 0, 0};
        b = {0, -1, 0};
    } else if (ax >= ay) {
        t = g.x > 0 ? Vec3{0, 0, -1} : Vec3{0, 0, 1};
        b = {0, -1, 0};
    } else {
        t = {1, 0, 0};
        b = g.y > 0 ? Vec3{0, 0, 1} : Vec3{0, 0, -1};
    }
}

double number(const World &w, const std::string &key, double fallback)
{
    auto it = w.numbers.find(key);
    return it == w.numbers.end() ? fallback : it->second;
}

}   // namespace

Vec3 snis_from_ecumene(const Vec3 &e) { return {e.x, -e.z, e.y}; }
Vec3 ecumene_from_snis(const Vec3 &g) { return {g.x, g.z, -g.y}; }

std::vector<std::string> write_snis(const World &world, const BakedWorld &b, const std::string &dir, int size)
{
    namespace fs = std::filesystem;
    fs::create_directories(dir);
    std::vector<std::string> files;
    const std::string stem = (fs::path(dir) / world.name).string();
    const int n = b.size;

    // A world whose air hides its ground (Venus, a sub-Neptune) is drawn as
    // its cloud tops: the lab's scattering is a clear shell, not a deck. In
    // between, the air layer's colour comes in over the ground, and the
    // scattering shell thins as it does.
    const double cover = b.air ? b.air_cover : 0.0;
    const double deck = smooth01((cover - 0.5) / 0.45);

    // The detail mask weights the ground's materials where the ground shows,
    // and a deck's filaments where only cloud tops do (a giant; a full deck; a
    // deck baked down into the surface maps that hides the ground). The tiles
    // written below follow the same choice.
    const bool cloud_tops =
        b.detail.empty() || deck >= 1 || (!b.air && surface_visibility(world).visible < 0.05);
    // The cloud tops' relief: the deck layer's own normal when it is a layer.
    const std::vector<float> &top_normal = b.air && deck > 0 && !b.air->normal.empty() ? b.air->normal : b.normal;
    // Turbulent filaments against calm streaks, by how tilted the cloud tops
    // are. A deck's tilts are small (Jupiter's 90th percentile ~0.002 to
    // 0.005 by resolution, Neptune's ~0.009, Venus's ~0.0006): full filaments
    // from a tilt of 0.004, or from the world's own 90th percentile if it is
    // stormier, so a calm deck stays calm and a stormy one still varies. The
    // old fixed gain (12) left every giant at a quarter.
    double billow_gain = 0.75 / 0.004;
    if (cloud_tops && !top_normal.empty()) {
        std::vector<float> tilt(top_normal.size() / 4);
        for (std::size_t t = 0; t < tilt.size(); t++)
            tilt[t] = std::hypot(top_normal[t * 4], top_normal[t * 4 + 1]);
        auto p90 = tilt.begin() + std::ptrdiff_t(tilt.size() * 9 / 10);
        std::nth_element(tilt.begin(), p90, tilt.end());
        billow_gain = 0.75 / std::max(double(*p90), 0.004);
    }

    std::vector<uint8_t> albedo, normal, orm, clouds, emission, detail, detail2, height;
    const bool has_height = !b.height.empty() && deck < 1 && b.height_max_m > b.height_min_m + 10.0;
    const double h_span = std::max(b.height_max_m - b.height_min_m, 1.0);
    const std::size_t px = static_cast<std::size_t>(size) * size;
    for (int file = 0; file < 6; file++) {
        albedo.assign(px * 3, 0), normal.assign(px * 3, 0), orm.assign(px * 4, 0);
        clouds.assign(px * 4, 0), emission.assign(px * 4, 0), detail.assign(px * 4, 0), detail2.assign(px * 3, 0);
        if (has_height)
            height.assign(px * 3, 0);
        for (int j = 0; j < size; j++)
            for (int i = 0; i < size; i++) {
                const std::size_t k = static_cast<std::size_t>(j) * size + i;
                const Vec3 g = gl_direction(FILE_FACE[file], i, j, size);
                const Vec3 e = ecumene_from_snis(g);
                float a[4], s[4];
                sample_map(b.albedo, n, e.x, e.y, e.z, a);
                if (b.air && deck > 0) {
                    sample_map(b.air->albedo, n, e.x, e.y, e.z, s);
                    for (int c = 0; c < 3; c++)
                        a[c] = float((1 - deck) * a[c] + deck * s[c]);
                }
                for (int c = 0; c < 3; c++)
                    albedo[k * 3 + c] = srgb_byte(a[c]);

                // The normal: Ecumene's east-north-up at e, into the game's
                // frame, then onto the mesh's tangent frame there.
                float m[4];
                sample_map(b.normal, n, e.x, e.y, e.z, m);
                const double cl = std::sqrt(std::max(0.0, 1 - e.y * e.y));
                Vec3 east = cl > 1e-6 ? unit(cross({0, 1, 0}, e)) : Vec3{1, 0, 0};
                Vec3 north = cross(e, east);
                Vec3 ne = unit({m[0] * east.x + m[1] * north.x + m[2] * e.x, m[0] * east.y + m[1] * north.y + m[2] * e.y,
                                m[0] * east.z + m[1] * north.z + m[2] * e.z});
                if (deck > 0)   // cloud tops: as smooth as the deck's normal says; flat enough here
                    ne = unit({ne.x * (1 - deck) + e.x * deck, ne.y * (1 - deck) + e.y * deck,
                               ne.z * (1 - deck) + e.z * deck});
                const Vec3 ng = snis_from_ecumene(ne);
                Vec3 ta, ba;
                mesh_axes(g, ta, ba);
                const Vec3 t = unit(minus(ta, scaled(g, dot(g, ta))));
                Vec3 bt = cross(g, t);
                if (dot(bt, ba) < 0)
                    bt = scaled(bt, -1);
                normal[k * 3 + 0] = byte(dot(ng, t) * 0.5 + 0.5);
                normal[k * 3 + 1] = byte(dot(ng, bt) * 0.5 + 0.5);
                normal[k * 3 + 2] = byte(dot(ng, g) * 0.5 + 0.5);

                float o[4];
                sample_map(b.orm, n, e.x, e.y, e.z, o);
                const double rough = (1 - deck) * o[1] + deck * 0.9;
                o[0] = float((1 - deck) * o[0] + deck);   // a deck's tops are unoccluded
                orm[k * 4 + 0] = byte(o[0]);
                orm[k * 4 + 1] = byte(rough);
                orm[k * 4 + 2] = 0;
                orm[k * 4 + 3] = byte(o[0]);   // the sun's occlusion: the same (the lab's ao-sun)

                if (!b.clouds.empty()) {
                    float c[4];
                    sample_map(b.clouds, n, e.x, e.y, e.z, c);
                    for (int ch = 0; ch < 3; ch++)
                        clouds[k * 4 + ch] = srgb_byte(c[ch]);
                    clouds[k * 4 + 3] = byte(c[3] * (1 - deck));
                }
                if (!cloud_tops) {
                    // The lab premultiplies a 4-channel cube's colour by its alpha, so
                    // detail1 packs rock, soil, ice as shares of alpha = rock+soil+ice+grass
                    // (grass = alpha - r - g - b). detail2 is 3-channel RGB (unpremultiplied):
                    // r = forest, g = water, b = clearcoat.
                    float w[4];
                    sample_map(b.detail, n, e.x, e.y, e.z, w);
                    const double sum4 = std::min(1.0, double(w[0]) + w[1] + w[2] + w[3]);
                    const double denom = std::max(sum4, 1e-6);
                    for (int ch = 0; ch < 3; ch++)
                        detail[k * 4 + ch] = byte(w[ch] / denom);
                    detail[k * 4 + 3] = byte(sum4 * (1 - deck));
                    if (!b.detail2.empty()) {
                        float w2[4];
                        sample_map(b.detail2, n, e.x, e.y, e.z, w2);
                        detail2[k * 3 + 0] = byte(w2[0] * (1 - deck));
                        detail2[k * 3 + 1] = byte(w2[1] * (1 - deck));
                        detail2[k * 3 + 2] = byte(w2[2] * (1 - deck));
                    }
                } else {
                    // Gas/ice giants & opaque cloud decks: weight turbulent cloud filaments (r)
                    // against calm silky streaks (g) from the cloud-top normal relief.
                    float m[4];
                    sample_map(top_normal, n, e.x, e.y, e.z, m);
                    const double billow = std::clamp(std::hypot(double(m[0]), double(m[1])) * billow_gain + 0.25, 0.0, 1.0);
                    detail[k * 4 + 0] = byte(billow);
                    detail[k * 4 + 1] = byte(1.0 - billow);
                    detail[k * 4 + 2] = 0;
                    detail[k * 4 + 3] = 255;
                }
                if (has_height) {
                    float hv[4];
                    sample_map(b.height, n, e.x, e.y, e.z, hv);
                    const uint8_t hb = byte((double(hv[0]) - b.height_min_m) / h_span);
                    height[k * 3 + 0] = height[k * 3 + 1] = height[k * 3 + 2] = hb;
                }
                if (!b.emission.empty()) {
                    float l[4];
                    sample_map(b.emission, n, e.x, e.y, e.z, l);
                    const double top = std::max({double(l[0]), double(l[1]), double(l[2])});
                    const double lum = 0.2126 * l[0] + 0.7152 * l[1] + 0.0722 * l[2];
                    const double nits = lum * WHITE_IN_SUN_NITS * (1 - deck);
                    if (top > 0 && nits > 1.0) {
                        for (int ch = 0; ch < 3; ch++)
                            emission[k * 4 + ch] = srgb_byte(l[ch] / top);
                        emission[k * 4 + 3] = byte(std::log10(nits) / 8.0);
                    }
                }
            }
        auto put = [&](const char *kind, int channels, const std::vector<uint8_t> &data) {
            files.push_back(stem + "-" + kind + std::to_string(file) + ".png");
            write_png8(files.back(), size, size, channels, data);
        };
        put("albedo", 3, albedo);
        put("normal", 3, normal);
        put("orm", 4, orm);
        if (!b.clouds.empty() && deck < 1)
            put("clouds", 4, clouds);
        if (!b.emission.empty())
            put("emission", 4, emission);
        put("detail", 4, detail);
        put("detail2", 3, detail2);
        if (has_height)
            put("height", 3, height);
    }

    // The planet: its kind, its air for the lab's scattering, its clouds'
    // height, its ring.
    const bool giant = !is_rocky(world);
    const double radius = number(world, "body.radius_km", giant ? 69911 : 6371);
    const double g = number(world, "body.gravity", 9.81);
    const double bar = number(world, "composition.atmosphere_bar", giant ? 1 : 0);
    const double water = number(world, "composition.water", 0);
    const Visibility vis = surface_visibility(world);
    std::string kind = "rocky";
    if (giant)
        kind = number(world, "giant.temperature", giant_top_k(number(world, "star.insolation", 1))) < 100 ? "ice-giant"
                                                                                                        : "gas-giant";
    // Earthlike: air over ground that shows, wet or not too dusty. A veiled
    // world (Venus's deck, Titan's haze) is seen as its tops, not as ground
    // under Earth's air.
    else if (bar > 0.05 && vis.visible > 0.5 && (water > 0.1 || number(world, "rock.dust", 0) < 0.7))
        kind = "earthlike";
    std::string gas = world.texts.count("composition.atmosphere") ? world.texts.at("composition.atmosphere") : "";
    const double mu = gas == "co2" ? 44 : gas == "h2" ? 2.3 : gas == "n2" ? 28 : giant ? 2.3 : 29;
    // The air the limb shows: over a deck, the cold air above the cloud tops
    // (Venus's upper haze at ~230 K, not its 740 K surface).
    const double top_k = number(world, "giant.temperature", giant_top_k(number(world, "star.insolation", 1)));
    const double tk = giant ? giant_top_k(number(world, "star.insolation", 1))
                            : deck * top_k + (1 - deck) * mean_surface_k(number(world, "star.insolation", 1), bar);
    // The column of molecules over Earth's: pressure over gravity, by the
    // molecules' mass.
    const double column = giant ? 0.3 : bar * (9.81 / g) * (29 / mu);
    const double haze = giant ? 0.025 : bar > 0 ? number(world, "composition.haze", 0) * bar + 0.025 : 0.0;
    const double dust = number(world, "rock.dust", 0);
    const double rust = number(world, "rock.rust", 0);
    std::ofstream t(stem + "-planet.txt");
    t << "# " << world.name << ", for SNIS pbr_lab (--planet-maps " << world.name << "): written by ecumene\n";
    t << "kind " << kind << "\n";
    t << "radius_km " << radius << "\n";
    // The pole's tilt from the orbit's axis, degrees: the lab leans the game's z
    // (the pole) this far off its scene's up.
    t << "obliquity_deg " << spin(world).obliquity_deg << "\n";
    // The limb. A world drawn as its deck still has air above the deck: thin
    // gas and the haze over it (Titan's detached haze, Venus's upper haze),
    // which is what lights its limb. A gas giant's limb is its stratospheric
    // haze, pale, not Rayleigh blue (Jupiter, Saturn); an ice giant's keeps
    // the blue of its clear upper air (Uranus, Neptune).
    const bool ice_giant = kind == "ice-giant";
    double air_col = column * (1 - deck) + deck * 0.12;
    // Dust haze: on thin-air Mars (6 mbar) dust dominates the limb (~0.25); on
    // a thicker desert atmosphere, keep haze modest so the surface stays crisp.
    double dust_haze = dust > 0 && bar > 0 ? (0.025 + dust * (0.06 + 0.20 / (1.0 + 4.0 * bar))) : 0.0;
    double air_haze = std::max(haze, dust_haze) * (1 - deck) +
                      deck * std::clamp(0.03 * number(world, "composition.haze", 1) * bar, 0.05, 0.25);
    double whiten = dust > 0 ? 0.7 * dust / (1.0 + 2.5 * bar) : 0.0;
    if (giant && !ice_giant)
        whiten = 0.85, air_haze = std::max(air_haze, 0.06);
    // Over a deck, the haze's droplets decide the colour: sulfuric acid
    // droplets of about a micron (Venus) scatter nearly grey; small organic
    // aggregates (Titan's tholins) leave the limb blue.
    const std::string family = world.texts.count("giant.family") ? world.texts.at("giant.family") : "";
    if (deck > 0)
        whiten = std::max(whiten, deck * (family == "sulfuric" ? 0.9 : 0.6));
    t << "air_density " << air_col << "\n";
    t << "air_haze " << air_haze << "\n";
    t << "air_whiten " << whiten << "\n";
    if (dust > 0 && bar > 0 && deck < 0.5) {
        // Real mineral dust scatters warm butterscotch/ochre, not neutral grey.
        const double tr = 0.95 + 0.05 * rust;
        const double tg = 0.88 - 0.24 * rust;
        const double tb = 0.78 - 0.42 * rust;
        t << "air_haze_tint " << tr << " " << tg << " " << tb << "\n";
    }
    t << "air_scale_height_km " << 8.314 * tk / (mu / 1000 * g) / 1000 << "\n";
    t << "surface_visible " << vis.visible << "\n";
    t << "cloud_height " << (b.clouds.empty() || deck >= 1 ? 0.0 : CLOUD_TOP_KM / radius) << "\n";
    if (!b.emission.empty())
        t << "emission nits\n";
    if (has_height)
        t << "height_min_km " << b.height_min_m / 1000.0 << "\nheight_max_km " << b.height_max_m / 1000.0 << "\n";
    // The detail tiles: PREFIX-detail-MATERIAL-{albedo,normal}.png, the tile's
    // span in km (sampled again at 1/8 and 1/64 of it), the mask's channels.
    {
        const DetailTiles tiles = make_detail_tiles(world, radius * 1.5707963267948966 / size, 1024,
                                                   cloud_tops ? DetailSurface::CloudTops : DetailSurface::Ground);
        write_detail_tiles(tiles, stem + "-", "-", files);
        t << "detail_km " << tiles.tile_km
          << "\ndetail_mask premultiplied: rgb rock soil ice, grass a-r-g-b; detail2 rgb: forest water clearcoat\n";
    }
    if (b.ring.size > 0) {
        files.push_back(stem + "-ring.png");
        write_png8(files.back(), b.ring.size, b.ring.size, 4, b.ring.rgba);
        t << "ring_inner " << b.ring.window_inner << "\nring_outer " << b.ring.window_outer << "\nring_polar 1\n";
    }
    files.push_back(stem + "-planet.txt");
    return files;
}

}   // namespace ecumene
