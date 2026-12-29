#!/usr/bin/env python3
# Lit globes from an Ecumene bake's equirects: albedo with relief from the
# normal map, clouds over it, and emission added (tone-mapped compressively,
# so a lava world's hot and cooler melt both read). One light, one exposure for every world.
# Physically based where the bake says so: Lambert diffuse times the
# occlusion, and GGX specular (Smith masking, Schlick Fresnel) from the ORM
# map's roughness, so a sea shows the sun's glint and rough land none.
# Hills hide the low sun from the ground behind them, by the height map.
import json, os, struct, zlib
import numpy as np
from PIL import Image

LIGHT = np.array([-0.55, 0.35, 0.76]) / np.linalg.norm([-0.55, 0.35, 0.76])

def lin(c): return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)
def srgb(c):
    c = np.clip(c, 0, 1); return np.where(c <= 0.0031308, c * 12.92, 1.055 * c ** (1 / 2.4) - 0.055)

def load(path, srgb_encoded):
    a = np.asarray(Image.open(path).convert('RGBA'), float) / 255
    if srgb_encoded:
        a[..., :3] = lin(a[..., :3])
    return a

def load16(path):
    # A 16-bit RGB PNG as Ecumene writes it (rows plain, or differences from the row above): Pillow keeps only 8 bits of it.
    data = open(path, 'rb').read()
    w, h, bits, kind = struct.unpack('>IIBB', data[16:26])
    packed, at = b'', 8
    while at < len(data):
        size, = struct.unpack('>I', data[at:at + 4])
        if data[at + 4:at + 8] == b'IDAT':
            packed += data[at + 8:at + 8 + size]
        at += size + 12
    rows = np.frombuffer(zlib.decompress(packed), np.uint8).reshape(h, -1)
    if (bits, kind) != (16, 2) or not np.isin(rows[:, 0], (0, 2)).all():
        raise ValueError(f'{path}: not a 16-bit RGB PNG of Ecumene\'s')
    px = rows[:, 1:].copy()
    for y in np.flatnonzero(rows[:, 0] == 2):
        px[y] += px[y - 1] if y else 0
    return px.view('>u2').reshape(h, w, 3) / 65535.0

def load_glow(path, bits):   # bakes before 2026-12-25 hold 8 bits, and say no `bits`
    return lin(load16(path)) if bits == 16 else load(path, True)[..., :3]

def sample(img, lat, lon):
    h, w = img.shape[:2]
    px = ((lon / (2 * np.pi) + 0.5) % 1) * w - 0.5
    py = np.clip((0.5 - lat / np.pi) * h - 0.5, 0, h - 1.001)
    x0 = np.floor(px).astype(int); y0 = py.astype(int)
    ax = (px - x0)[..., None]; ay = (py - y0)[..., None]
    x1 = (x0 + 1) % w; x0 %= w
    return (img[y0, x0] * (1 - ax) + img[y0, x1] * ax) * (1 - ay) + (img[y0 + 1, x0] * (1 - ax) + img[y0 + 1, x1] * ax) * ay

def load_ground(path, meta):
    """A rocky world's height above its mean radius, in radii, its seas at their level; None if the bake can't say."""
    info, radius = meta['maps'].get('height'), meta.get('body', {}).get('radius_km')
    if meta.get('kind') != 'rocky' or not radius or not info or 'min_m' not in info or not os.path.exists(path):
        return None
    h = np.asarray(Image.open(path), float)
    h = info['min_m'] + h / (65535 if info.get('bits') == 16 else 255) * (info['max_m'] - info['min_m'])
    sea = meta.get('surface', {}).get('sea_level_m')
    return (h if sea is None else np.maximum(h, sea))[..., None] / (radius * 1000)

def sunlit(up, L, ground, where):
    """How much of the sun each point sees over the hills between, 0..1: marched along the ray to it.
    where(points) -> latitude, longitude. Only low sun is marched: no hill hides a high one."""
    sun = (up * L).sum(-1)
    seen = (sun > 0).astype(float)
    top = float(ground.max())
    # Past the terminator a height h still sees the sun to a depth of sqrt(2h); ahead of it, a hill's
    # slope is rarely over 30 degrees at a map's scale.
    low = (sun > -np.sqrt(2 * max(top - float(ground.min()), 0)) - 0.01) & (sun < 0.5) & (up[..., 2] > 0)
    if not low.any():
        return seen
    u = up[low]
    p = u * (1 + sample(ground, *where(u)))
    v = np.ones(len(u))
    for t in np.geomspace(0.002, 0.2, 48):
        q = p + L * t
        r = np.linalg.norm(q, axis=-1)
        clear = r - 1 - sample(ground, *where(q / r[:, None]))[:, 0]
        v = np.minimum(v, np.clip(clear / (t * 0.012) + 0.5, 0, 1))   # an edge a map's texels wide, not the sun's half degree
    seen[low] = v
    return seen

def specular(N, L, rough, f0=0.02):
    # GGX: the light reflected toward the viewer (+z) for unit sun, times N.L.
    V = np.array([0.0, 0.0, 1.0])
    H = (L + V) / np.linalg.norm(L + V)
    nl = np.clip((N * L).sum(-1, keepdims=True), 0, 1)
    nv = np.clip(N[..., 2:3], 1e-4, 1)
    nh = np.clip((N * H).sum(-1, keepdims=True), 0, 1)
    a2 = np.maximum(rough * rough, 1e-3) ** 2
    D = a2 / (np.pi * (nh * nh * (a2 - 1) + 1) ** 2)
    k = a2 ** 0.5 / 2
    G = nl / (nl * (1 - k) + k) * nv / (nv * (1 - k) + k)
    F = f0 + (1 - f0) * (1 - float(np.clip(V @ H, 0, 1))) ** 5
    return D * G * F / (4 * nv) * np.ones(3)

def globe(bake_dir, name, n=480, lon0=0.0, relief=1.0, night=False, glow_exposure=2.2, tilt=0.0, regolith=False, minnaert=0.0, gain=2.2, exposure='auto',
          light=LIGHT, bare=False):
    # night: the side away from the star, lit only by its own glow (at glow_exposure);
    # tilt: the north pole leans toward the viewer by this many radians
    # regolith: an airless world's dust (SNIS's pbr_lit): Lommel-Seeliger blended
    # with Lambert, so the disc barely darkens toward its limb
    # minnaert: a giant's limb darkening exponent (Minnaert 1941), ~1.1; 0 Lambert
    # gain: the sun's strength (2.2 is the sheets' exposure; under 1 never saturates)
    # light: the unit direction to the star, in view space (+z toward the viewer)
    # bare: the ground alone, without its clouds and air (to see under a veil)
    p = lambda m: f'{bake_dir}/{name}_{m}_equirect.png'
    meta = json.load(open(f'{bake_dir}/{name}_world.json'))
    albedo = load(p('albedo'), True)
    normal = load(p('normal'), False)
    orm = load(p('orm'), False) if os.path.exists(p('orm')) else None
    clouds = load(p('clouds'), False) if os.path.exists(p('clouds')) and not bare else None
    emission = None
    if 'emission' in meta['maps'] and os.path.exists(p('emission')):   # a stale file has no entry
        emission = load_glow(p('emission'), meta['maps']['emission'].get('bits')) * meta['maps']['emission']['scale']
    u = (np.arange(n) + 0.5) / n * 2 - 1
    x, y = np.meshgrid(u, -u)
    r2 = x * x + y * y
    z = np.sqrt(np.clip(1 - r2, 0, 1))
    ct, st = np.cos(tilt), np.sin(tilt)
    py_, pz_ = y * ct - z * st, y * st + z * ct          # the view turned into the planet's frame
    lat = np.arcsin(np.clip(py_, -1, 1)); lon = np.arctan2(x, pz_) + lon0
    up = np.stack([x, y, z], -1)
    # east and north at each point, in view space (the globe turns about its axis)
    ce, se = np.cos(lon - lon0), -np.sin(lon - lon0)
    east = np.stack([ce, se * st, se * ct], -1)
    north = np.cross(up, east)
    tn = sample(normal, lat, lon)[..., :3] * 2 - 1
    tn[..., :2] *= relief
    N = tn[..., 0:1] * east + tn[..., 1:2] * north + tn[..., 2:3] * up
    N /= np.linalg.norm(N, axis=-1, keepdims=True) + 1e-9
    L = np.asarray(light, float) / np.linalg.norm(light)
    lit = np.clip((N * L).sum(-1), 0, 1)[..., None]
    nv = np.clip(N[..., 2:3], 1e-3, 1)
    if regolith:
        lit = 0.4 * lit + 0.6 * 2 * lit / np.maximum(lit + nv, 1e-4)
    elif minnaert > 0:
        lit = lit ** minnaert * nv ** (minnaert - 1)
    geo = np.clip((up * L).sum(-1), 0, 1)[..., None]
    ground = None if night else load_ground(p('height'), meta)
    if ground is None:
        seen = np.clip(geo * 8, 0, 1)   # no relief light past the terminator
    else:
        def where(q):
            return (np.arcsin(np.clip(q[..., 1] * ct - q[..., 2] * st, -1, 1)),
                    np.arctan2(q[..., 0], q[..., 1] * st + q[..., 2] * ct) + lon0)
        seen = sunlit(up, L, ground, where)[..., None]
    lit = lit * seen
    a = sample(albedo, lat, lon)[..., :3]
    occ = 1.0
    if orm is not None:
        o = sample(orm, lat, lon)
        occ = o[..., 0:1]
    col = a * lit * occ * gain + a * 0.003
    if orm is not None:
        col = col + specular(N, L, o[..., 1:2]) * seen * gain
    if night:
        col = a * 0.0
        geo = geo * 0.0
    cover = 0
    if clouds is not None:
        # The cloud's shadow (SNIS's pbr_lit): the cover where the ray to the
        # sun crosses the cloud layer, ~0.003 radii up; at most half the light.
        mu = np.clip((up * L).sum(-1, keepdims=True), 0.05, 1)
        q = up + L * (0.003 / mu)
        q /= np.linalg.norm(q, axis=-1, keepdims=True)
        qy, qz = q[..., 1] * ct - q[..., 2] * st, q[..., 1] * st + q[..., 2] * ct
        shade = sample(clouds, np.arcsin(np.clip(qy, -1, 1)), np.arctan2(q[..., 0], qz) + lon0)[..., 3:4]
        col = col * (1 - 0.5 * shade)
        c = sample(clouds, lat, lon)
        cover = c[..., 3:4]
        col = col * (1 - cover) + c[..., :3] * geo * gain * cover
    air = None if bare else meta['maps'].get('air')
    if air is not None:
        # The air as its own layer over the surface and its clouds (the
        # bake's layers): seen by its cover, lit by its own normal.
        q = lambda m: f'{bake_dir}/{name}_air_{m}_equirect.png'
        # Seen along a slant the path is 1/mu as long: thin at the disc's
        # centre, whole at the limb. The bake's cover is the whole disc's, whose
        # mean path is 2 (the mean of 1/mu over it), so half that at the centre.
        mu_v = np.clip(up[..., 2:3], 0.03, 1)
        ca = 1 - (1 - min(air['cover'], 0.999999)) ** (0.5 / mu_v)
        aa = sample(load(q('albedo'), True), lat, lon)[..., :3]
        an = sample(load(q('normal'), False), lat, lon)[..., :3] * 2 - 1
        AN = an[..., 0:1] * east + an[..., 1:2] * north + an[..., 2:3] * up
        AN /= np.linalg.norm(AN, axis=-1, keepdims=True) + 1e-9
        alit = np.clip((AN * L).sum(-1), 0, 1)[..., None] * np.clip(geo * 8, 0, 1)
        acol = aa * alit * gain + aa * 0.003
        if 'clouds' in air['maps']:
            ac = sample(load(q('clouds'), False), lat, lon)
            acol = acol * (1 - ac[..., 3:4]) + ac[..., :3] * geo * gain * ac[..., 3:4]
        if night:
            acol = acol * 0.0
        col = col * (1 - ca) + acol * ca
        # the glows on screen: the ground's through the air, the air's by its cover
        if emission is not None:
            emission = sample(emission, lat, lon) * (1 - ca)
        if 'emission' in air['maps']:
            ae = sample(load_glow(q('emission'), air.get('emission_bits')) * air['emission_scale'], lat, lon) * ca
            emission = ae if emission is None else emission + ae
        glow_sampled = emission is not None
    else:
        glow_sampled = False
    if emission is not None:
        e = (emission if glow_sampled else sample(emission, lat, lon)) * (1 - 0.7 * cover)
        m = e.max(-1, keepdims=True)   # tone-map by the brightest channel: the glow keeps its colour
        # A compressive curve (exposure times glow, to the 0.7): lava at 900 K
        # is ~1/30 as bright as at 1400 K, and both should read.
        col = col + e / np.maximum(m, 1e-9) * (1 - np.exp(-(glow_exposure * m) ** 0.7)) * (gain / 2.2)
    # Exposure: 'auto' lowers it (never raises it) so the lit disc's brightest
    # channel, at its 99.5th percentile, sits at 0.95: bright decks and ice
    # stay readable. A float fixes it.
    if exposure == 'auto':
        bright = col.max(-1)[r2 < 1]
        p = float(np.percentile(bright, 99.5)) if bright.size else 0.0
        factor = min(1.0, 0.95 / p) if p > 0 else 1.0
    else:
        factor = float(exposure)
    if factor != 1.0:
        col = col * factor
    out = np.zeros((n, n, 4)); out[..., :3] = srgb(col)
    out[..., 3] = np.clip((1 - np.sqrt(r2)) * n / 2, 0, 1)
    img = Image.fromarray((out * 255 + 0.5).astype(np.uint8), 'RGBA')
    img.info['exposure'] = factor
    return img



def ringed(bake_dir, name, n=480, tilt=0.45, light=LIGHT, **kw):
    """The globe with its ring (NAME_ring.png), seen tilted, the ring in the planet's
    equatorial plane: in front of the globe below it, behind above it, and in the
    planet's shadow where the globe hides the star. The image spans the ring."""
    meta = json.load(open(f'{bake_dir}/{name}_world.json'))
    info = meta['maps']['ring']
    ring = np.asarray(Image.open(f'{bake_dir}/{name}_ring.png').convert('RGBA'), float) / 255
    a0, a1 = info['inner_r'], info['outer_r']
    cover = ring[..., 3].max(0)
    seen = np.nonzero(cover > 0.02)[0]
    extent = 1.04 * (a0 + (a1 - a0) * (seen[-1] + 1) / ring.shape[1] if seen.size else info['ring_outer_r'])
    m = int(round(n / extent)) // 2 * 2                   # the globe's diameter, pixels
    light = np.asarray(light, float) / np.linalg.norm(light)
    gimg = globe(bake_dir, name, n=m, tilt=tilt, light=light, **kw)
    factor = gimg.info['exposure']   # the ring takes the globe's exposure
    g = np.asarray(gimg, float) / 255
    u = ((np.arange(n) + 0.5) / n * 2 - 1) * extent
    x, y = np.meshgrid(u, -u)
    ct, st = np.cos(tilt), np.sin(tilt)
    z = -y * ct / st                                      # where the view ray meets the ring plane
    P = np.stack([x, y, z], -1)
    r = np.linalg.norm(P, axis=-1)
    py_, pz_ = y * ct - z * st, y * st + z * ct
    phi = np.arctan2(x, pz_)
    col = np.clip((r - a0) / (a1 - a0) * ring.shape[1], 0, ring.shape[1] - 1).astype(int)
    row = np.clip(((phi + np.pi) / (2 * np.pi) * ring.shape[0]).astype(int), 0, ring.shape[0] - 1)
    tex = ring[row, col]
    alpha = tex[..., 3] * ((r >= a0) & (r <= a1))
    axis = np.array([0, ct, st])
    b = (P * light).sum(-1); c = r * r - 1
    shadow = (b < 0) & (b * b > c)
    lit = 2.2 * max(abs(float(axis @ light)), 0.15)
    rgb = lin(tex[..., :3]) * lit * factor * np.where(shadow, 0.03, 1)[..., None]
    out = np.zeros((n, n, 4))
    out[..., :3] = srgb(rgb); out[..., 3] = alpha
    # the globe, centred
    canvas = np.zeros((n, n, 4)); o = (n - m) // 2
    canvas[o:o + m, o:o + m] = g
    disc = x * x + y * y < 1
    front = z > np.sqrt(np.clip(1 - x * x - y * y, 0, 1))
    behind = alpha * ~(disc & ~front)                     # hidden where the globe is in front
    ga = canvas[..., 3:4]
    def over(top, ta, bottom, ba):
        oa = ta + ba * (1 - ta)
        return (top * ta + bottom * ba * (1 - ta)) / np.maximum(oa, 1e-9), oa
    c1, a1_ = over(canvas[..., :3], ga, out[..., :3], (behind * ~front)[..., None])
    fa = (alpha * front)[..., None]
    c2, a2 = over(out[..., :3], fa, c1, a1_)
    res = np.concatenate([c2, a2], -1)
    img = Image.fromarray((np.clip(res, 0, 1) * 255 + 0.5).astype(np.uint8), 'RGBA')
    img.info['exposure'] = factor
    return img


if __name__ == '__main__':
    import argparse
    ap = argparse.ArgumentParser(description='Render a lit globe from an Ecumene bake directory (equirects).')
    ap.add_argument('bake_dir')
    ap.add_argument('name', help="the world's name, as in NAME_albedo_equirect.png")
    ap.add_argument('out', help='output PNG (RGBA)')
    ap.add_argument('--size', type=int, default=480)
    ap.add_argument('--lon', type=float, default=0.0, help='longitude at the centre, radians')
    ap.add_argument('--night', action='store_true', help='the side away from the star, by its own glow')
    ap.add_argument('--glow-exposure', type=float, default=2.2)
    ap.add_argument('--tilt', type=float, default=None, help='pole toward the viewer, radians (default 0, or 0.45 with a ring)')
    ap.add_argument('--no-ring', action='store_true')
    ap.add_argument('--bare', action='store_true', help='the ground alone, without clouds or air')
    a = ap.parse_args()
    kw = dict(lon0=a.lon, night=a.night, glow_exposure=a.glow_exposure, bare=a.bare)
    meta = json.load(open(f'{a.bake_dir}/{a.name}_world.json'))
    if 'ring' in meta['maps'] and not a.no_ring:
        ringed(a.bake_dir, a.name, n=a.size, tilt=0.45 if a.tilt is None else a.tilt, **kw).save(a.out)
    else:
        globe(a.bake_dir, a.name, n=a.size, tilt=a.tilt or 0.0, **kw).save(a.out)
