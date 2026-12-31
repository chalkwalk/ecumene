"""Tests for tools/globe.py's lighting, tools/diversity.py and tools/sheet.py.

Run from the repository root: python3 -m unittest tests.test_sheet -v
"""
import json
import os
import sys
import tempfile
import unittest

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tools'))
import globe  # noqa: E402
import diversity  # noqa: E402
import sheet  # noqa: E402


def fake_bake(d, name='w', w=64, grey=128):
    """A bake dir with a flat grey world: albedo, flat normal, world.json."""
    with open(f'{d}/{name}_world.json', 'w') as f:
        json.dump({'maps': {}}, f)
    Image.new('RGB', (w, w // 2), (grey, grey, grey)).save(f'{d}/{name}_albedo_equirect.png')
    Image.new('RGB', (w, w // 2), (128, 128, 255)).save(f'{d}/{name}_normal_equirect.png')
    return name


class Png16(unittest.TestCase):
    def test_load16_reads_both_filters(self):
        # As src/core/png.cpp writes 16 bits: each row plain (0) or its difference from the one above (2).
        import struct
        import zlib
        want = np.random.default_rng(1).integers(0, 65536, (5, 4, 3)).astype('>u2')
        raw = np.frombuffer(want.tobytes(), np.uint8).reshape(5, -1)
        rows = b''
        for y, kind in enumerate((0, 2, 2, 0, 2)):
            rows += bytes([kind]) + (raw[y] - (raw[y - 1] if kind else 0)).astype(np.uint8).tobytes()
        with tempfile.TemporaryDirectory() as d:
            with open(f'{d}/a.png', 'wb') as f:
                f.write(b'\x89PNG\r\n\x1a\n')
                for name, data in ((b'IHDR', struct.pack('>IIBBBBB', 4, 5, 16, 2, 0, 0, 0)), (b'IDAT', zlib.compress(rows)), (b'IEND', b'')):
                    f.write(struct.pack('>I', len(data)) + name + data + struct.pack('>I', zlib.crc32(name + data)))
            np.testing.assert_array_equal(np.round(globe.load16(f'{d}/a.png') * 65535).astype(int), want.astype(int))


class GlobeLight(unittest.TestCase):
    def test_globe_light_moves_terminator(self):
        with tempfile.TemporaryDirectory() as d:
            name = fake_bake(d)
            right = np.asarray(globe.globe(d, name, n=64, light=np.array([1.0, 0, 0])), float)[..., :3].sum(-1)
            left = np.asarray(globe.globe(d, name, n=64, light=np.array([-1.0, 0, 0])), float)[..., :3].sum(-1)
            self.assertGreater(right[:, 40:].mean(), right[:, :24].mean() + 20)
            self.assertGreater(left[:, :24].mean(), left[:, 40:].mean() + 20)


class HillShadows(unittest.TestCase):
    """A ridge along the meridian 45 degrees east, on a grey world of 1000 km radius."""
    def seen(self, d, name, sun, east):
        """The equator's brightness at a longitude, the sun overhead at another (degrees east)."""
        light = np.array([np.sin(np.radians(sun)), 0, np.cos(np.radians(sun))])
        img = globe.lin(np.asarray(globe.globe(d, name, n=400, light=light, exposure=1.0), float)[..., :3] / 255)
        return img[200, int(200 * (1 + np.sin(np.radians(east)))), 0]

    def ridge(self, d, km=20, sea_m=None):
        name = fake_bake(d, w=512)
        meta = {'kind': 'rocky', 'body': {'radius_km': 1000.0}, 'surface': {},
                'maps': {'height': {'bits': 16, 'min_m': 0.0, 'max_m': 1000.0 * km}}}
        if sea_m is not None:
            meta['surface']['sea_level_m'] = sea_m
        with open(f'{d}/{name}_world.json', 'w') as f:
            json.dump(meta, f)
        h = np.zeros((256, 512), np.uint16)
        h[:, 318:322] = 65535
        Image.fromarray(h).save(f'{d}/{name}_height_equirect.png')
        return name

    def test_a_ridge_shades_the_ground_behind_it(self):
        with tempfile.TemporaryDirectory() as d:
            flat = self.seen(d, self.ridge(d, 0.001), -30, 48)    # the sun 12 degrees high there
            self.assertGreater(flat, 0.03)
            self.assertLess(self.seen(d, self.ridge(d, 20), -30, 48), 0.3 * flat)

    def test_a_drowned_ridge_casts_none(self):
        with tempfile.TemporaryDirectory() as d:
            self.assertGreater(self.seen(d, self.ridge(d, 20, sea_m=20000.0), -30, 48), 0.03)

    def test_low_sun_is_not_dimmed_twice(self):
        """Flat ground 3 degrees from the terminator has the sun's cosine, no less."""
        with tempfile.TemporaryDirectory() as d:
            got = self.seen(d, self.ridge(d, 0.001), -67, 20)
            self.assertAlmostEqual(got / (globe.lin(128 / 255) * 2.2 * np.sin(np.radians(3))), 1, delta=0.25)


def disc_rgba(n, fill):
    """An n x n RGBA globe image: fill(x, y) -> grey 0..1 inside the unit disc."""
    u = (np.arange(n) + 0.5) / n * 2 - 1
    x, y = np.meshgrid(u, -u)
    inside = x * x + y * y < 1
    g = np.clip(fill(x, y), 0, 1)
    out = np.zeros((n, n, 4))
    out[..., :3] = g[..., None]
    out[..., 3] = inside
    return (out * 255 + 0.5).astype(np.uint8)


class Features(unittest.TestCase):
    def test_banding_separates_bands_from_noise(self):
        bands = disc_rgba(128, lambda x, y: 0.5 + 0.3 * np.sign(np.sin(12 * y)))
        rng = np.random.default_rng(1)
        noise = disc_rgba(128, lambda x, y: 0.5 + 0.2 * rng.standard_normal(x.shape))
        self.assertGreater(diversity.features(diversity.grey_matched(bands))['banding'], 0.8)
        self.assertLess(diversity.features(diversity.grey_matched(noise))['banding'], 0.2)

    def test_grey_matched_moments(self):
        img = disc_rgba(96, lambda x, y: 0.3 + 0.4 * (x + 1) / 2)
        g = diversity.grey_matched(img)
        inside = ~np.isnan(g)
        self.assertAlmostEqual(float(g[inside].mean()), 0.5, delta=0.01)
        self.assertAlmostEqual(float(g[inside].std()), 0.18, delta=0.01)
        self.assertTrue(np.isnan(g[0, 0]))

    def test_uniform_world_features_finite(self):
        img = disc_rgba(64, lambda x, y: 0.5 + 0 * x)
        f = diversity.features(diversity.grey_matched(img))
        self.assertEqual(set(f), {'contrast', 'slope', 'edges', 'banding', 'blobs'})
        for k, v in f.items():
            self.assertTrue(np.isfinite(v), k)

    def test_features_ignore_outside_disc(self):
        a = disc_rgba(96, lambda x, y: 0.5 + 0.2 * np.sin(9 * x) * np.cos(7 * y))
        b = a.copy()
        u = (np.arange(96) + 0.5) / 96 * 2 - 1
        x, y = np.meshgrid(u, -u)
        b[x * x + y * y >= 1] = [255, 0, 0, 0]
        fa = diversity.features(diversity.grey_matched(a))
        fb = diversity.features(diversity.grey_matched(b))
        for k in fa:
            self.assertAlmostEqual(fa[k], fb[k], places=9, msg=k)


class GlobeLayers(unittest.TestCase):
    def test_glow_under_air(self):
        """A glowing world under air (a young lava world): the glow fades
        with the air's cover, the air's own glow adds; nothing breaks."""
        with tempfile.TemporaryDirectory() as d:
            name = fake_bake(d)
            meta = {'maps': {'emission': {'scale': 1.0},
                             'air': {'cover': 0.5, 'maps': ['albedo', 'normal', 'emission'], 'emission_scale': 1.0}}}
            with open(f'{d}/{name}_world.json', 'w') as f:
                json.dump(meta, f)
            Image.new('RGB', (64, 32), (255, 80, 0)).save(f'{d}/{name}_emission_equirect.png')
            Image.new('RGB', (64, 32), (128, 128, 128)).save(f'{d}/{name}_air_albedo_equirect.png')
            Image.new('RGB', (64, 32), (128, 128, 255)).save(f'{d}/{name}_air_normal_equirect.png')
            Image.new('RGB', (64, 32), (0, 0, 40)).save(f'{d}/{name}_air_emission_equirect.png')
            img = np.asarray(globe.globe(d, name, n=48, night=True), float)
            self.assertEqual(img.shape, (48, 48, 4))
            self.assertGreater(img[24, 24, 0], img[24, 24, 2])   # the ground's glow shows through


class SpreadNovelty(unittest.TestCase):
    def test_spread_zero_for_identical(self):
        self.assertEqual(diversity.spread(np.array([[1.0, 2.0], [1.0, 2.0], [1.0, 2.0]])), 0.0)

    def test_novelty_nearest(self):
        got = diversity.novelty(np.array([[0.0, 0.0], [3.0, 4.0]]), np.array([[0.0, 0.0], [10.0, 0.0]]))
        np.testing.assert_allclose(got, [0.0, 5.0])

    def test_normalise_constant_column_is_zero(self):
        x = diversity.normalise([{'a': 1.0, 'b': 5.0}, {'a': 3.0, 'b': 5.0}])
        np.testing.assert_allclose(x[:, 1], [0.0, 0.0])
        np.testing.assert_allclose(x[:, 0], [-1.0, 1.0])


class Sheet(unittest.TestCase):
    def test_cache_key_changes_with_content(self):
        with tempfile.NamedTemporaryFile() as b:
            k1 = sheet.cache_key('look = 1\nseed = 1\n', b.name)
            k2 = sheet.cache_key('look = 1\nseed = 2\n', b.name)
            self.assertNotEqual(k1, k2)
            self.assertEqual(k1, sheet.cache_key('look = 1\nseed = 1\n', b.name))

    def test_seed_variants_named_apart(self):
        text = 'look = 1\nseed = 7\nname = "x"\n\n[body]\nradius_km = 100\n'
        out = sheet.seed_variants(text, 'x', 3)
        self.assertEqual([n for n, _ in out], ['x_s1', 'x_s2', 'x_s3'])
        for k, (n, t) in enumerate(out, 1):
            self.assertIn(f'seed = {k}\n', t)
            self.assertIn(f'name = "{n}"', t)
            self.assertNotIn('seed = 7', t)
            self.assertIn('radius_km = 100', t)

    def test_seed_variants_without_name_or_seed(self):
        out = sheet.seed_variants('look = 1\n[body]\nradius_km = 100\n', 'y', 2)
        self.assertEqual([n for n, _ in out], ['y_s1', 'y_s2'])
        self.assertTrue(out[1][1].startswith('seed = 2\nname = "y_s2"\n'))

    def test_failed_bake_cell(self):
        img = sheet.cell_image(None, 32)
        a = np.asarray(img)
        self.assertEqual(a.shape[:2], (32, 64))
        self.assertGreater(int(a[16, 16, 0]), 200)     # the cross, on the diagonal
        self.assertLess(int(a[16, 16, 1]), 60)
        row = sheet.report_row('w.toml', 'w', None, 'bake failed: x')
        self.assertEqual(row['error'], 'bake failed: x')
        self.assertIsNone(row['novelty'])


class Structure(unittest.TestCase):
    def test_flat_world_has_no_structure(self):
        """The sphere's own shading is divided out: a flat grey world is flat."""
        with tempfile.TemporaryDirectory() as d:
            name = fake_bake(d)
            g, f = sheet.structure((d, name), 64)
            self.assertLess(f['contrast'], 0.01)

    def test_clouds_lit_like_the_ground(self):
        """Clouds as bright as the ground beneath them read flat: the cloud
        layer takes the same sun as the ground."""
        with tempfile.TemporaryDirectory() as d:
            name = fake_bake(d, grey=200)
            c = np.zeros((32, 64, 4), np.uint8)
            c[..., :3] = round(255 * globe.lin(200 / 255))   # clouds are stored linear, albedo sRGB
            c[:, :32, 3] = 255     # half the globe under whole cover
            Image.fromarray(c, 'RGBA').save(f'{d}/{name}_clouds_equirect.png')
            g, f = sheet.structure((d, name), 64)
            # 0.21 with the clouds at a fixed sun; ~0.013 left is the ambient
            # term, which globe.py gives the ground and not the clouds (too
            # little for its banding, a share of the contrast, to mean anything)
            self.assertLess(f['contrast'], 0.02)

    def test_bright_flat_world_has_no_structure(self):
        """A bright world (a giant's white clouds) must not saturate the
        render, or dividing the shading out leaves a dark centre."""
        with tempfile.TemporaryDirectory() as d:
            name = fake_bake(d, grey=240)
            g, f = sheet.structure((d, name), 64)
            self.assertLess(f['contrast'], 0.01)

    @unittest.skipIf(os.name == 'nt', 'its stand-in program is a shell script')
    def test_drawn_worlds(self):
        with tempfile.TemporaryDirectory() as d:
            fake = os.path.join(d, 'ecumene')
            with open(fake, 'w') as f:
                f.write('#!/bin/sh\nprintf \'look = 1\\n# drawn: class icy, star M4\\nseed = %s\\nname = "drawn_%s"\\n\' "$2" "$2"\n')
            os.chmod(fake, 0o755)
            got = sheet.drawn_worlds(fake, 3, first=5)
            self.assertEqual([n for n, t in got], ['drawn_5', 'drawn_6', 'drawn_7'])
            self.assertIn('seed = 6', got[1][1])
            self.assertEqual(sheet.drawn_class(got[0][1]), 'icy')

    def test_nearest_other(self):
        got = diversity.nearest_other(np.array([[0.0, 0.0], [3.0, 4.0], [3.0, 5.0]]))
        np.testing.assert_allclose(got, [5.0, 1.0, 1.0])



def fake_ring(d, name):
    """Adds a ring to a fake bake: a uniform white strip from 1.5 to 2.2 radii."""
    with open(f'{d}/{name}_world.json') as f:
        meta = json.load(f)
    meta['maps']['ring'] = {'inner_r': 1.5, 'outer_r': 2.2, 'ring_outer_r': 2.2}
    with open(f'{d}/{name}_world.json', 'w') as f:
        json.dump(meta, f)
    Image.new('RGBA', (32, 8), (120, 120, 120, 255)).save(f'{d}/{name}_ring.png')


class Exposure(unittest.TestCase):
    def disc(self, img):
        a = np.asarray(img, float)
        return a[..., :3][a[..., 3] > 250]

    def test_auto_exposure_unclips_bright(self):
        with tempfile.TemporaryDirectory() as d:
            name = fake_bake(d, grey=250)
            img = globe.globe(d, name, n=96, exposure='auto')
            px = self.disc(img)
            self.assertLess((px.max(-1) >= 255).mean(), 0.01)
            self.assertLess(img.info['exposure'], 1.0)

    def test_auto_exposure_leaves_dark(self):
        with tempfile.TemporaryDirectory() as d:
            name = fake_bake(d, grey=90)   # sRGB 90: albedo ~0.1
            auto = globe.globe(d, name, n=64, exposure='auto')
            fixed = globe.globe(d, name, n=64, exposure=1.0)
            self.assertTrue(np.array_equal(np.asarray(auto), np.asarray(fixed)))
            self.assertEqual(auto.info['exposure'], 1.0)

    def test_ring_shares_exposure(self):
        with tempfile.TemporaryDirectory() as d:
            name = fake_bake(d, grey=250)
            fake_ring(d, name)
            g = globe.globe(d, name, n=40, tilt=0.45, exposure='auto')
            r = globe.ringed(d, name, n=96, exposure='auto')
            self.assertAlmostEqual(r.info['exposure'], g.info['exposure'], delta=0.02)   # the ring's globe is drawn at its own size
            full = globe.lin(np.asarray(globe.ringed(d, name, n=96, exposure=1.0), float)[..., :3] / 255)
            half = globe.lin(np.asarray(globe.ringed(d, name, n=96, exposure=0.5), float)[..., :3] / 255)
            ring_only = (np.asarray(globe.ringed(d, name, n=96, exposure=1.0))[..., 3] > 250)
            ring_only[22:74, 22:74] = False   # leave the globe (42 px across, centred) out
            ratio = half[ring_only].max() / full[ring_only].max()
            self.assertAlmostEqual(ratio, 0.5, delta=0.03)


if __name__ == '__main__':
    unittest.main()
