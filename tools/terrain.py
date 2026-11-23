#!/usr/bin/env python3
"""A height map's structure, measured the same way for a bake and for real
elevation data (docs/terrain-measure.md):

  tau        flow-accumulation exponent: P(A > a) ~ a^-tau (real rivers ~0.43)
  concavity  Flint's law: S ~ A^-concavity on channels (real 0.4 to 0.6; noise ~0)
  rough      structure-function slope: mean |dh| at lag l ~ l^rough (real 0.5-0.8; smooth ~1)
  skew       skewness of land heights (carved valleys, filled basins: positive)
  drainage   share of land draining more than 100 texel areas
  flat       share of land with a gradient under 0.1 x the median sloping gradient

All on land, on an equirectangular map (north up, longitude wrapping), areas
weighted by cos(latitude), distances in km.

  tools/terrain.py BAKE_DIR NAME      an Ecumene bake's NAME_height_equirect.png
  tools/terrain.py --dem PATH         real elevation in metres (.npy, or ETOPO's
                                      OPeNDAP .dods), land above 0
"""
import argparse
import heapq
import json
import os
import sys

import numpy as np
from PIL import Image

LAGS = (1, 2, 4, 8, 16, 32, 64)
CHANNEL = 100.0


def _geometry(h, radius_km):
    H, W = h.shape
    lat = np.radians(90 - (np.arange(H) + 0.5) / H * 180)
    cos = np.maximum(np.cos(lat), 1e-3)
    dy = np.pi / H * radius_km
    dx = 2 * np.pi / W * radius_km * cos
    return cos, dx, dy


def _offsets():
    return [(-1, -1), (-1, 0), (-1, 1), (0, -1), (0, 1), (1, -1), (1, 0), (1, 1)]


def fill(h, land):
    """Priority flood from the sea (or the lowest land texel): every land texel
    is raised to its spill level plus a whisker, so water always runs down."""
    H, W = h.shape
    f = h.astype(np.float64).copy()
    done = ~land.copy()
    heap = []
    if done.all() or not done.any():
        start = np.unravel_index(np.argmin(np.where(land, h, np.inf)), h.shape)
        done[:] = False
        done[start] = True
        heap.append((f[start], start[0], start[1]))
    else:
        edge = land & (np.roll(done, 1, 0) | np.roll(done, -1, 0) | np.roll(done, 1, 1) | np.roll(done, -1, 1))
        for y, x in zip(*np.nonzero(edge)):
            for dy, dx in _offsets():
                yy, xx = y + dy, (x + dx) % W
                if 0 <= yy < H and done[yy, xx] and not land[yy, xx]:
                    break
            else:
                continue
            done[y, x] = True
            heapq.heappush(heap, (f[y, x], y, x))
    eps = 1e-9 * (np.ptp(h[land]) + 1)
    while heap:
        z, y, x = heapq.heappop(heap)
        for dy, dx in _offsets():
            yy, xx = y + dy, (x + dx) % W
            if 0 <= yy < H and not done[yy, xx]:
                done[yy, xx] = True
                f[yy, xx] = max(f[yy, xx], z + eps)
                heapq.heappush(heap, (f[yy, xx], yy, xx))
    return f


def receivers(f, land, radius_km=6371.0):
    """D8 steepest descent by true distance on the filled map; -1 where a texel
    leaves land (or has no lower neighbour)."""
    H, W = f.shape
    cos, dx, dy = _geometry(f, radius_km)
    best = np.zeros((H, W))
    rec = np.full((H, W), -1, np.int64)
    ys, xs = np.mgrid[0:H, 0:W]
    for oy, ox in _offsets():
        yy = ys + oy
        ok = (yy >= 0) & (yy < H)
        yyc = np.clip(yy, 0, H - 1)
        xx = (xs + ox) % W
        dist = np.hypot(ox * dx[:, None] * np.ones((1, W)), oy * dy)
        drop = np.where(ok, (f - f[yyc, xx]) / dist, -np.inf)
        better = drop > best
        best = np.where(better, drop, best)
        rec = np.where(better, yyc * W + xx, rec)
    rec[~land] = -1
    return rec, best


def accumulate(h, land, radius_km=6371.0, rec=None, f=None):
    """Drained area of every land texel, in equatorial texel areas."""
    if f is None:
        f = fill(h, land)
    if rec is None:
        rec, _ = receivers(f, land, radius_km)
    cos, _, _ = _geometry(h, radius_km)
    area = (cos[:, None] * np.ones((1, h.shape[1]))).ravel().copy()
    area[~land.ravel()] = 0
    order = np.argsort(-f.ravel(), kind='stable')
    r = rec.ravel()
    for t in order:
        if land.flat[t] and r[t] >= 0:
            area[r[t]] += area[t]
    return area.reshape(h.shape)


def _fit(x, y):
    ok = np.isfinite(x) & np.isfinite(y)
    if ok.sum() < 2:
        return float('nan')
    return float(np.polyfit(x[ok], y[ok], 1)[0])


def measure(h, land, radius_km=6371.0, max_lat=90.0):
    h = np.asarray(h, np.float64)
    land = np.asarray(land, bool)
    H, W = h.shape
    if max_lat < 90:   # e.g. leave out ice sheets, which no river shaped
        lat = 90 - (np.arange(H) + 0.5) / H * 180
        land = land & (np.abs(lat) < max_lat)[:, None]
    if land.sum() < 100:   # an ocean world: nothing to measure
        return {k: float('nan') for k in ('tau', 'concavity', 'rough', 'skew', 'drainage', 'flat')}
    cos, dx, dy = _geometry(h, radius_km)
    wgt = cos[:, None] * np.ones((1, W))
    f = fill(h, land)
    rec, _ = receivers(f, land, radius_km)
    A = accumulate(h, land, radius_km, rec, f)
    wl = wgt[land]

    # tau
    a = np.logspace(1, 3, 20)
    Al = A[land]
    P = np.array([wl[Al > v].sum() for v in a]) / wl.sum()
    tau = -_fit(np.log(a), np.log(np.maximum(P, 1e-12)))

    # concavity: on channels, slope to the receiver against drained area
    r = rec.ravel()
    t = np.nonzero(land.ravel() & (r >= 0) & (A.ravel() > CHANNEL))[0]
    conc = float('nan')
    if t.size > 10:
        ty, tx = np.divmod(t, W)
        ry, rx = np.divmod(r[t], W)
        ddx = np.minimum(np.abs(tx - rx), W - np.abs(tx - rx)) * dx[ty]
        dist = np.hypot(ddx, np.abs(ty - ry) * dy)
        S = (h.ravel()[t] - h.ravel()[r[t]]) / dist
        keep = S > 0
        if keep.sum() > 10:
            la, ls = np.log(A.ravel()[t][keep]), np.log(S[keep])
            bins = np.linspace(la.min(), la.max(), 12)
            idx = np.digitize(la, bins)
            bx = np.array([la[idx == k].mean() if (idx == k).sum() > 3 else np.nan for k in range(1, 13)])
            by = np.array([np.median(ls[idx == k]) if (idx == k).sum() > 3 else np.nan for k in range(1, 13)])
            conc = -_fit(bx, by)

    # rough: lags in km, the same at every latitude
    S = []
    for lag in LAGS:
        tot = wsum = 0.0
        for y in range(H):
            k = min(int(round(lag / cos[y])), W // 4)
            if k < 1:
                continue
            both = land[y] & np.roll(land[y], -k)
            if both.any():
                d = np.abs(np.roll(h[y], -k) - h[y])[both]
                tot += cos[y] * d.sum()
                wsum += cos[y] * d.size
        S.append(tot / wsum if wsum else np.nan)
    rough = _fit(np.log(np.array(LAGS, float)), np.log(np.maximum(np.array(S), 1e-12)))

    # skew
    hl = h[land]
    mu = (wl * hl).sum() / wl.sum()
    sd = np.sqrt((wl * (hl - mu) ** 2).sum() / wl.sum())
    skew = float((wl * (hl - mu) ** 3).sum() / wl.sum() / sd ** 3) if sd > 0 else 0.0

    drainage = float(wl[Al > CHANNEL].sum() / wl.sum())

    gy, gx = np.gradient(h)
    grad = np.hypot(gx / dx[:, None], gy / dy)[land]
    sloped = grad[grad > 0]
    med = np.median(sloped) if sloped.size else 0.0
    flat = float(wl[grad < 0.1 * med].sum() / wl.sum()) if med > 0 else 1.0
    return {'tau': float(tau), 'concavity': float(conc), 'rough': float(rough), 'skew': skew,
            'drainage': drainage, 'flat': flat}


def _area_down(z, width):
    H, W = z.shape
    fy, fx = H // (width // 2), W // width
    z = z[:fy * (width // 2), :fx * width]
    return z.reshape(width // 2, fy, width, fx).mean((1, 3))


def load_dem(path, width):
    """Real elevation, metres, to km at width x width/2 (area-averaged)."""
    if path.endswith('.dods'):
        b = open(path, 'rb').read()
        i = b.index(b'\nData:\n') + 7
        ny = int.from_bytes(b[i:i + 4], 'big')
        lat = np.frombuffer(b, '>f8', ny, i + 8)
        o = i + 8 + 8 * ny
        n = int.from_bytes(b[o:o + 4], 'big')
        z = np.frombuffer(b, '>f4', n, o + 8).reshape(ny, n // ny).astype(np.float64)
        if lat[0] < lat[-1]:
            z = z[::-1]
    else:
        z = np.load(path).astype(np.float64)
    z = _area_down(z, width) if z.shape[1] > width else z
    return z / 1000.0, z > 0


def load_bake(bake_dir, name, width=1024):
    meta = json.load(open(os.path.join(bake_dir, f'{name}_world.json')))
    hm = meta['maps']['height']
    raw = np.asarray(Image.open(os.path.join(bake_dir, f'{name}_height_equirect.png')), np.float64)
    h = (hm['min_m'] + raw / 65535.0 * (hm['max_m'] - hm['min_m'])) / 1000.0
    sea = h.min()
    h = _area_down(h, width) if h.shape[1] > width else h   # every map at one width: the measure depends on it
    return h, h > sea + 1e-3


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('bake_dir', nargs='?')
    ap.add_argument('name', nargs='?')
    ap.add_argument('--dem')
    ap.add_argument('--width', type=int, default=1024)
    ap.add_argument('--json', action='store_true')
    ap.add_argument('--max-lat', type=float, default=90.0, help='measure only land within this latitude')
    a = ap.parse_args()
    if a.dem:
        h, land = load_dem(a.dem, a.width)
    elif a.bake_dir and a.name:
        h, land = load_bake(a.bake_dir, a.name, a.width)
    else:
        ap.error('give BAKE_DIR NAME, or --dem PATH')
    m = measure(h, land, max_lat=a.max_lat)
    if a.json:
        print(json.dumps(m))
    else:
        print(' '.join(f'{k}={v:.3f}' for k, v in m.items()))


if __name__ == '__main__':
    sys.exit(main())
