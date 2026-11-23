"""tools/terrain.py: the structure measure (no GPU needed)."""
import os
import subprocess
import sys
import tempfile
import unittest

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..', 'tools'))
import terrain  # noqa: E402

H, W = 256, 512


def fbm(hurst, seed=1, h=H, w=W):
    """Spectral fBm on an h x w grid (periodic), unit variance."""
    rng = np.random.default_rng(seed)
    ky = np.fft.fftfreq(h)[:, None]
    kx = np.fft.rfftfreq(w)[None, :]
    k = np.sqrt(kx * kx + ky * ky)
    k[0, 0] = 1
    amp = k ** (-(hurst + 1))
    amp[0, 0] = 0
    spec = amp * (rng.normal(size=amp.shape) + 1j * rng.normal(size=amp.shape))
    f = np.fft.irfft2(spec, s=(h, w))
    return (f - f.mean()) / f.std()


def band(h=H):
    """Land only between latitudes -40 and 40, so cos(lat) stays near 1."""
    lat = 90 - (np.arange(h) + 0.5) / h * 180
    return (np.abs(lat) < 40)[:, None] & np.ones((1, W), bool)


class Rough(unittest.TestCase):
    def test_rough_recovers_hurst(self):
        h = fbm(0.7)
        m = terrain.measure(h, np.ones_like(h, bool), 6371)
        self.assertLess(abs(m['rough'] - 0.7), 0.1, m)

    def test_rough_smooth_is_one(self):
        from numpy.fft import fft2, ifft2
        h = fbm(0.7)
        yy, xx = np.meshgrid(np.fft.fftfreq(H), np.fft.fftfreq(W), indexing='ij')
        g = np.exp(-2 * (np.pi * 16) ** 2 * (xx * xx + yy * yy))
        smooth = np.real(ifft2(fft2(h) * g))
        m = terrain.measure(smooth, np.ones_like(h, bool), 6371)
        self.assertGreater(m['rough'], 0.9, m)


class Drainage(unittest.TestCase):
    def test_funnel_one_outlet(self):
        """A bowl ringed by sea with one notch in its rim: it all leaves by the notch."""
        y, x = np.mgrid[0:H, 0:W]
        r = np.hypot(x - W / 2, y - H / 2)
        land = r < 60
        h = np.where(land, 0.01 * r + 0.1, -1.0)
        notch = (np.abs(y - H / 2) < 1) & (x > W / 2 + 55) & land
        h[notch] = 0.0
        area = terrain.accumulate(h, land)
        w = np.cos(np.radians(90 - (np.arange(H) + 0.5) / H * 180))[:, None] * np.ones((1, W))
        # the rim's outer texels run straight into the sea beside them; all the rest leaves by the notch
        inner = w[land & (r < 58)].sum()
        self.assertGreater(area.max(), 0.99 * inner)
        self.assertLessEqual(area.max(), w[land].sum() * (1 + 1e-9))

    def test_fbm_has_no_concavity(self):
        h = fbm(0.7, seed=3)
        m = terrain.measure(h, band(), 6371)
        self.assertLess(abs(m['concavity']), 0.15, m)

    def test_flint_on_synthetic_river(self):
        """A trunk river fed by steep side slopes; along it S = A^-0.5."""
        y0, half = H // 2, 40
        land = np.zeros((H, W), bool)
        land[y0 - half:y0 + half + 1, 1:W - 1] = True
        h = np.full((H, W), -1.0)
        x = np.arange(W, dtype=float)
        A = np.maximum(W - 1 - x, 1) * (2 * half + 1)   # area reaching the trunk at column x (it flows to x = 0)
        trunk = np.cumsum(A ** -0.5)                    # S = A^-0.5: steep upstream, gentle near the mouth
        for dy in range(-half, half + 1):
            h[y0 + dy, 1:W - 1] = trunk[1:W - 1] + 0.5 * abs(dy) * (1 + 0.01 * x[1:W - 1])
        # ridges walling the strip (its sides and far end), so it drains only by x = 0
        land[y0 - half - 1, 1:W] = land[y0 + half + 1, 1:W] = True
        land[y0 - half:y0 + half + 1, W - 1] = True
        h[y0 - half - 1, 1:W] = h[y0 + half + 1, 1:W] = 1e3
        h[y0 - half:y0 + half + 1, W - 1] = 1e3
        m = terrain.measure(h, land, 6371)
        self.assertTrue(0.4 < m['concavity'] < 0.6, m)


class Flat(unittest.TestCase):
    def test_flat_counts_plains(self):
        h = fbm(0.7, seed=5)
        h[:, :W // 2] = 1.0
        m = terrain.measure(h, np.ones_like(h, bool), 6371)
        self.assertTrue(0.4 < m['flat'] < 0.6, m)


class Cli(unittest.TestCase):
    def test_cli_on_dem(self):
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, 'dem.npy')
            np.save(p, (1000 * fbm(0.7, h=64, w=128)).astype(np.float32))
            tool = os.path.join(os.path.dirname(__file__), '..', 'tools', 'terrain.py')
            out = subprocess.run([sys.executable, tool, '--dem', p, '--width', '128'],
                                 capture_output=True, text=True, check=True).stdout
            nums = [float(t.split('=')[1]) for t in out.split() if '=' in t]
            self.assertEqual(len(nums), 6)
            self.assertTrue(all(np.isfinite(nums)))


if __name__ == '__main__':
    unittest.main()
