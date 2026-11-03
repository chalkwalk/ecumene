#!/usr/bin/env python3
# Lit globes from an Ecumene bake's equirects: albedo with relief from the
# normal map, clouds over it, and emission added (tone-mapped, so a lava
# world's glow saturates gently). One light, one exposure for every world.
import json, os
import numpy as np
from PIL import Image

def lin(c): return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)
def srgb(c):
    c = np.clip(c, 0, 1); return np.where(c <= 0.0031308, c * 12.92, 1.055 * c ** (1 / 2.4) - 0.055)

def load(path, srgb_encoded):
    a = np.asarray(Image.open(path).convert('RGBA'), float) / 255
    if srgb_encoded:
        a[..., :3] = lin(a[..., :3])
    return a

def sample(img, lat, lon):
    h, w = img.shape[:2]
    px = ((lon / (2 * np.pi) + 0.5) % 1) * w - 0.5
    py = np.clip((0.5 - lat / np.pi) * h - 0.5, 0, h - 1.001)
    x0 = np.floor(px).astype(int); y0 = py.astype(int)
    ax = (px - x0)[..., None]; ay = (py - y0)[..., None]
    x1 = (x0 + 1) % w; x0 %= w
    return (img[y0, x0] * (1 - ax) + img[y0, x1] * ax) * (1 - ay) + (img[y0 + 1, x0] * (1 - ax) + img[y0 + 1, x1] * ax) * ay

def globe(bake_dir, name, n=480, lon0=0.0, relief=1.0, night=False, glow_exposure=2.2):
    # night: the side away from the star, lit only by its own glow (at glow_exposure)
    p = lambda m: f'{bake_dir}/{name}_{m}_equirect.png'
    meta = json.load(open(f'{bake_dir}/{name}_world.json'))
    albedo = load(p('albedo'), True)
    normal = load(p('normal'), False)
    clouds = load(p('clouds'), False) if os.path.exists(p('clouds')) else None
    emission = None
    if 'emission' in meta['maps'] and os.path.exists(p('emission')):   # a stale file has no entry
        emission = load(p('emission'), True)[..., :3] * meta['maps']['emission']['scale']
    u = (np.arange(n) + 0.5) / n * 2 - 1
    x, y = np.meshgrid(u, -u)
    r2 = x * x + y * y
    z = np.sqrt(np.clip(1 - r2, 0, 1))
    lat = np.arcsin(np.clip(y, -1, 1)); lon = np.arctan2(x, z) + lon0
    up = np.stack([x, y, z], -1)
    # east and north at each point, in view space (the globe turns about y)
    east = np.stack([np.cos(lon - lon0), np.zeros_like(x), -np.sin(lon - lon0)], -1)
    north = np.cross(up, east)
    tn = sample(normal, lat, lon)[..., :3] * 2 - 1
    tn[..., :2] *= relief
    N = tn[..., 0:1] * east + tn[..., 1:2] * north + tn[..., 2:3] * up
    N /= np.linalg.norm(N, axis=-1, keepdims=True) + 1e-9
    L = np.array([-0.55, 0.35, 0.76]); L /= np.linalg.norm(L)
    lit = np.clip((N * L).sum(-1), 0, 1)[..., None]
    geo = np.clip((up * L).sum(-1), 0, 1)[..., None]
    lit = lit * np.clip(geo * 8, 0, 1)   # no relief light past the terminator
    a = sample(albedo, lat, lon)[..., :3]
    col = a * lit * 2.2 + a * 0.015
    if night:
        col = a * 0.0
        geo = geo * 0.0
    cover = 0
    if clouds is not None:
        c = sample(clouds, lat, lon)
        cover = c[..., 3:4]
        col = col * (1 - cover) + c[..., :3] * geo * 2.2 * cover
    if emission is not None:
        e = sample(emission, lat, lon) * (1 - 0.7 * cover)
        m = e.max(-1, keepdims=True)   # tone-map by the brightest channel: the glow keeps its colour
        col = col + e / np.maximum(m, 1e-9) * (1 - np.exp(-glow_exposure * m))
    out = np.zeros((n, n, 4)); out[..., :3] = srgb(col)
    out[..., 3] = np.clip((1 - np.sqrt(r2)) * n / 2, 0, 1)
    return Image.fromarray((out * 255 + 0.5).astype(np.uint8), 'RGBA')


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
    a = ap.parse_args()
    globe(a.bake_dir, a.name, n=a.size, lon0=a.lon, night=a.night, glow_exposure=a.glow_exposure).save(a.out)
