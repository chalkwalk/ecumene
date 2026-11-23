"""How different a set of worlds is, in structure (PRINCIPLES §7).

Each world is its surface as seen on a globe (tools/sheet.py's surface_rgba:
lit from the viewer, the sphere's shading divided out), turned to grey and
matched in mean and contrast, so colour, brightness and lighting don't count:
what's left is structure. A few features describe it; spread is how far apart a set of worlds
is, and novelty how far each is from the nearest known world. Metrics explain,
eyes decide (PRINCIPLES §2): the sheets are always shown beside these numbers.
"""
import numpy as np

MATCH_MEAN, MATCH_STD = 0.5, 0.18
EDGE = 0.08          # a gradient (matched grey a pixel) that counts as an edge
BLOB_BLUR = 3        # px, before counting local extrema
FLAT = 1 / 255       # luminance spread below one 8-bit step is rounding, not structure


class Grey(np.ndarray):
    """A matched grey globe: NaN outside the disc; .contrast is the
    luminance's standard deviation in the disc before matching."""
    contrast = 0.0

    def __array_finalize__(self, obj):
        self.contrast = getattr(obj, 'contrast', 0.0)


def grey_matched(rgba):
    """The globe's luminance in the disc (alpha > 0.5), set to mean 0.5 and
    standard deviation 0.18 there; NaN outside. A flat disc (spread under
    FLAT, rounding) stays at 0.5."""
    a = np.asarray(rgba, float) / 255
    lum = 0.2126 * a[..., 0] + 0.7152 * a[..., 1] + 0.0722 * a[..., 2]
    inside = a[..., 3] > 0.5
    v = lum[inside]
    sd = float(v.std()) if v.size else 0.0
    g = np.full(lum.shape, np.nan)
    g[inside] = MATCH_MEAN + (v - v.mean()) * (MATCH_STD / sd if sd > FLAT else 0.0)
    out = g.view(Grey)
    out.contrast = sd
    return out


def _box(img, r):
    """A box blur of radius r (edges clamped)."""
    k = 2 * r + 1
    p = np.pad(img, r, mode='edge')
    c = np.cumsum(np.cumsum(p, 0), 1)
    c = np.pad(c, ((1, 0), (1, 0)))
    return (c[k:, k:] - c[:-k, k:] - c[k:, :-k] + c[:-k, :-k]) / (k * k)


def _slope(g):
    """The log-log slope of the radially averaged power spectrum of the disc's
    central square: steeper (more negative) is smoother."""
    n = g.shape[0]
    h = int(n / np.sqrt(2)) // 2 * 2
    o = (n - h) // 2
    sq = np.nan_to_num(np.asarray(g)[o:o + h, o:o + h], nan=MATCH_MEAN)
    sq = sq - sq.mean()
    if float((sq * sq).mean()) < 1e-12 or h < 16:
        return 0.0
    p = np.abs(np.fft.fft2(sq)) ** 2
    f = np.fft.fftfreq(h) * h
    k = np.hypot(*np.meshgrid(f, f)).astype(int)
    radial = np.bincount(k.ravel(), p.ravel()) / np.maximum(np.bincount(k.ravel()), 1)
    ks = np.arange(2, h // 4)
    keep = radial[ks] > 0
    if keep.sum() < 3:
        return 0.0
    return float(np.polyfit(np.log(ks[keep]), np.log(radial[ks][keep]), 1)[0])


def features(grey):
    """Structure features of a matched grey globe (grey_matched's output)."""
    g = np.asarray(grey, float)
    inside = ~np.isnan(g)
    area = max(int(inside.sum()), 1)
    gz = np.where(inside, g, MATCH_MEAN)
    gy, gx = np.gradient(gz)
    # only where the neighbours are in the disc too, so the rim isn't an edge
    core = inside & np.roll(inside, 1, 0) & np.roll(inside, -1, 0) & np.roll(inside, 1, 1) & np.roll(inside, -1, 1)
    edges = float((np.hypot(gx, gy)[core] > EDGE).sum()) / max(int(core.sum()), 1)
    # banding: the share of the disc's variance that is a function of the row
    # (latitude, on an untilted globe) alone
    dev = np.where(inside, g - MATCH_MEAN, 0.0)
    total = float((dev * dev).sum())
    counts = inside.sum(1)
    rows = np.where(counts > 0, dev.sum(1) / np.maximum(counts, 1), 0.0)
    banding = float((rows * rows * counts).sum()) / total if total > 1e-12 else 0.0
    # blobs: strict local extrema of the blurred grey, per 1000 disc pixels
    b = _box(gz, BLOB_BLUR)
    nb = [np.roll(np.roll(b, dy, 0), dx, 1) for dy in (-1, 0, 1) for dx in (-1, 0, 1) if dy or dx]
    hi = np.all([b > x for x in nb], axis=0)
    lo = np.all([b < x for x in nb], axis=0)
    deep = _box(inside.astype(float), BLOB_BLUR + 1) > 0.999
    blobs = float(((hi | lo) & deep).sum()) * 1000.0 / area
    return {'contrast': float(getattr(grey, 'contrast', 0.0)), 'slope': _slope(g), 'edges': edges,
            'banding': banding, 'blobs': blobs}


def normalise(rows):
    """The feature dicts as z-scores over the set (columns in the first row's
    key order); a column that doesn't vary is 0."""
    keys = list(rows[0])
    x = np.array([[r[k] for k in keys] for r in rows], float)
    sd = x.std(0)
    return np.where(sd > 1e-12, (x - x.mean(0)) / np.where(sd > 1e-12, sd, 1.0), 0.0)


def spread(x):
    """The mean distance between every pair of worlds (rows)."""
    x = np.asarray(x, float)
    if len(x) < 2:
        return 0.0
    d = np.sqrt(((x[:, None, :] - x[None, :, :]) ** 2).sum(-1))
    return float(d[np.triu_indices(len(x), 1)].mean())


def novelty(x, known):
    """Each world's (row's) distance to its nearest known world."""
    x, known = np.asarray(x, float), np.asarray(known, float)
    return np.sqrt(((x[:, None, :] - known[None, :, :]) ** 2).sum(-1)).min(1)


def nearest_other(x):
    """Each world's (row's) distance to the nearest other row: novelty within
    a set, when there are no known worlds to measure against."""
    x = np.asarray(x, float)
    d = np.sqrt(((x[:, None, :] - x[None, :, :]) ** 2).sum(-1))
    np.fill_diagonal(d, np.inf)
    return d.min(1)
