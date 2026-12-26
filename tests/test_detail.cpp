// Detail tiles: each tile keeps the base map's mean (modulation 0.5), its
// normals are unit and lean the way its relief does, it wraps without a seam,
// and the same world makes the same tiles.

#include <cmath>

#include "check.hpp"
#include "core/detail.hpp"
#include "core/world.hpp"

using namespace ecumene;

int main()
{
    const World moon = parse_world("look = 1\nseed = 3\n[body]\nradius_km = 1737\n[rock]\ncraters = 1\n", "moon");
    const World mars = parse_world("look = 1\nseed = 3\n[composition]\natmosphere_bar = 0.006\n[rock]\ndust = 1\n", "mars");
    const int n = 128;
    DetailTiles a = make_detail_tiles(moon, 2.67, n), b = make_detail_tiles(moon, 2.67, n);
    CHECK(a.tile_km == 8);   // 4 base texels of 2.67 km, to a power of two
    for (int m = 0; m < DETAIL_TILES; m++) {
        const auto &al = a.albedo[std::size_t(m)], &no = a.normal[std::size_t(m)];
        CHECK(al == b.albedo[std::size_t(m)] && no == b.normal[std::size_t(m)]);
        double mean = 0, unit_err = 0, seam = 0, inner = 0;
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++) {
                const std::size_t t = std::size_t(j * n + i);
                mean += al[t * 4 + 1];
                const double l = std::hypot(no[t * 3], no[t * 3 + 1], no[t * 3 + 2]);
                unit_err = std::max(unit_err, std::abs(l - 1));
                // the step across the wrap, against steps inside the tile
                const std::size_t r = std::size_t(j * n + (i + 1) % n);
                (i == n - 1 ? seam : inner) += std::abs(al[r * 4 + 1] - al[t * 4 + 1]);
            }
        mean /= double(n) * n;
        seam /= n, inner /= double(n) * (n - 1);
        std::fprintf(stderr, "detail %s: mean %.3f, seam step %.4f, inner step %.4f\n", DETAIL_NAMES[m], mean, seam, inner);
        CHECK_NEAR(mean, 0.5, 0.02);
        CHECK(unit_err < 0.01);
        CHECK(seam < 3 * inner + 0.01);
    }
    CHECK(a.normal[7] != a.normal[0] && a.albedo[7] != a.albedo[0]);   // bedded rock isn't broken rock
    // Wind works the soil where there is air: the Martian tile differs from the Moon's.
    DetailTiles c = make_detail_tiles(mars, 2.67, n);
    CHECK(c.normal[1] != a.normal[1]);
    // Earth's water tile has neutral albedo, wave normals, and roughness variation;
    // its ice tile shifts from airless fractures to snowy sastrugi.
    const World earth =
        parse_world("look = 1\nseed = 11\n[body]\nradius_km = 6371\n[composition]\nwater = 2.7\natmosphere_bar = 1\n", "earth");
    DetailTiles e = make_detail_tiles(earth, 9.7, n);
    CHECK(e.normal[2] != a.normal[2]);
    double water_r_dev = 0, water_n_xy = 0;
    for (int t = 0; t < n * n; t++) {
        water_r_dev = std::max(water_r_dev, std::abs(double(e.albedo[5][std::size_t(t) * 4]) - 0.5));
        water_n_xy = std::max(water_n_xy, std::hypot(double(e.normal[5][std::size_t(t) * 3]), double(e.normal[5][std::size_t(t) * 3 + 1])));
    }
    CHECK(water_r_dev < 0.01);
    CHECK(water_n_xy > 0.02);
    // Gas giants get sheared cloud-filament detail tiles; turbulent Jupiter has
    // stronger cloud-top relief than calm, hazy Saturn.
    const World jup = parse_world(
        "look = 1\nseed = 1\n[body]\nradius_km = 71492\n[giant]\ntemperature = 165\nturbulence = 0.78\nhaze = 0.2\n", "jupiter");
    const World sat = parse_world(
        "look = 1\nseed = 1\n[body]\nradius_km = 60268\n[giant]\ntemperature = 135\nturbulence = 0.25\nhaze = 0.55\n", "saturn");
    DetailTiles dj = make_detail_tiles(jup, 109.0, n), ds = make_detail_tiles(sat, 92.0, n);
    double jup_mean = 0, jup_n_xy = 0, sat_n_xy = 0;
    for (int t = 0; t < n * n; t++) {
        jup_mean += dj.albedo[0][std::size_t(t) * 4 + 1];
        jup_n_xy += std::hypot(double(dj.normal[0][std::size_t(t) * 3]), double(dj.normal[0][std::size_t(t) * 3 + 1]));
        sat_n_xy += std::hypot(double(ds.normal[0][std::size_t(t) * 3]), double(ds.normal[0][std::size_t(t) * 3 + 1]));
    }
    CHECK_NEAR(jup_mean / (n * n), 0.5, 0.02);
    CHECK(jup_n_xy > sat_n_xy * 2.0);
    return test_result("detail");
}
