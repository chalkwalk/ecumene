#!/usr/bin/env python3
"""Contact sheets of many worlds, the greyscale test, and how diverse they are.

    tools/sheet.py NAME [WORLD.toml...] [--seeds N] [--draw N [--first K]] [--size 128]

bakes each world (cached in out/sheet-cache/, keyed by the file's text and the
binary), renders it as a lit globe at two phases (tools/globe.py), and writes
out/sheets/NAME/: sheet.png, grey.png (the surface, lit from the viewer with
the sphere's shading divided out, grey and contrast-matched: PRINCIPLES §7),
report.json and report.md. --seeds N turns each file into N worlds, seeds 1..N;
--draw N adds the worlds `ecumene draw K` gives for K = first..first+N-1.

Spread is how far apart the sheet's worlds are in structure; novelty is each
world's distance to the nearest known world (worlds/**, the sheet's own files
left out; with none left, the nearest other world on the sheet). Features are
measured on grey.png's surfaces. Both come from tools/diversity.py. Metrics explain, eyes decide
(PRINCIPLES §2): read them beside the sheets.
"""
import argparse
import glob
import hashlib
import json
import os
import re
import subprocess
import sys

import numpy as np
from PIL import Image, ImageDraw

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import diversity  # noqa: E402
import globe  # noqa: E402

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
SIDE_LIGHT = np.array([0.95, 0.2, 0.25]) / np.linalg.norm([0.95, 0.2, 0.25])
COLS = 6


def cache_key(text, binary):
    """The bake cache's key: the world file's text and the binary's mtime."""
    h = hashlib.sha1(text.encode())
    h.update(str(os.path.getmtime(binary)).encode())
    return h.hexdigest()[:16]


def _top_level(text):
    """The world file split at its first table header: (top, rest)."""
    m = re.search(r'^\s*\[', text, re.M)
    return (text, '') if m is None else (text[:m.start()], text[m.start():])


def world_name(text, fallback):
    m = re.search(r'^\s*name\s*=\s*"([^"]*)"', _top_level(text)[0], re.M)
    return m.group(1) if m else fallback


def seed_variants(text, name, n):
    """n copies of a world file with seeds 1..n, named NAME_sK: [(name, text)]."""
    top, rest = _top_level(text)
    top = re.sub(r'^\s*(seed|name)\s*=.*\n?', '', top, flags=re.M)
    return [(f'{name}_s{k}', f'seed = {k}\nname = "{name}_s{k}"\n' + top + rest) for k in range(1, n + 1)]


def drawn_worlds(binary, n, first=1):
    """The worlds `ecumene draw K` gives, K = first..first+n-1: [(name, text)]."""
    out = []
    for k in range(first, first + n):
        text = subprocess.run([binary, 'draw', str(k)], capture_output=True, text=True, check=True).stdout
        out.append((world_name(text, f'drawn_{k}'), text))
    return out


def drawn_class(text):
    """A drawn world's class, from its comment ('' if it isn't one)."""
    m = re.search(r'^# drawn: class (\w+)', text, re.M)
    return m.group(1) if m else ''


def bake(text, name, size, binary, cache_root):
    """Bake a world file's text, cached; (bake_dir, None) or (None, error)."""
    d = os.path.join(cache_root, f'{name}-{size}-{cache_key(text, binary)}')
    out = os.path.join(d, 'out')
    if os.path.exists(os.path.join(out, f'{name}_world.json')):
        return out, None
    os.makedirs(d, exist_ok=True)
    src = os.path.join(d, f'{name}.toml')
    with open(src, 'w') as f:
        f.write(text)
    try:
        r = subprocess.run([binary, 'bake', src, '-o', out, '--size', str(size), '--no-exr'],
                           capture_output=True, text=True, timeout=1200)
    except subprocess.TimeoutExpired:
        return None, 'bake timed out'
    if r.returncode != 0 or not os.path.exists(os.path.join(out, f'{name}_world.json')):
        return None, 'bake failed: ' + (r.stderr.strip().splitlines() or ['?'])[-1]
    return out, None


def _on_black(img):
    a = np.asarray(img.convert('RGBA'), float) / 255
    return Image.fromarray((a[..., :3] * a[..., 3:4] * 255 + 0.5).astype(np.uint8), 'RGB')


def cell_image(baked, n):
    """A world's cell, n high and 2n wide: lit as the sheet's sun, then from the
    side. baked is (bake_dir, name), or None for a failed bake: a red cross."""
    if baked is None:
        img = Image.new('RGB', (2 * n, n), (25, 25, 25))
        dr = ImageDraw.Draw(img)
        dr.line([(0, 0), (n - 1, n - 1)], fill=(230, 30, 30), width=3)
        dr.line([(0, n - 1), (n - 1, 0)], fill=(230, 30, 30), width=3)
        return img
    d, name = baked
    with open(os.path.join(d, f'{name}_world.json')) as f:
        ringed = 'ring' in json.load(f)['maps']
    draw = globe.ringed if ringed else globe.globe
    out = Image.new('RGB', (2 * n, n))
    first = draw(d, name, n=n, light=globe.LIGHT, exposure='auto')
    factor = first.info['exposure']   # the side view keeps the first's, so the two compare
    out.paste(_on_black(first), (0, 0))
    out.paste(_on_black(draw(d, name, n=n, light=SIDE_LIGHT, exposure=factor)), (n, 0))
    out.info['exposure'] = factor
    return out


HEAD_ON = np.array([0.0, 0.0, 1.0])
INNER = 0.9   # of the disc's radius: the limb, where the shading divided out is small, is left out
SURFACE_GAIN = 0.4   # dim enough that a white world doesn't saturate (albedo 1 gives 0.415)


def surface_rgba(baked, n):
    """The globe lit from the viewer, with the sphere's own shading divided
    out: what is left is the surface (albedo, relief, clouds), the same for
    every world's lighting. Grey RGBA, alpha the disc inside INNER."""
    d, name = baked
    a = np.asarray(globe.globe(d, name, n=n, light=HEAD_ON, gain=SURFACE_GAIN, exposure=1.0), float) / 255
    lum = globe.lin(0.2126 * a[..., 0] + 0.7152 * a[..., 1] + 0.0722 * a[..., 2])
    u = (np.arange(n) + 0.5) / n * 2 - 1
    x, y = np.meshgrid(u, -u)
    r2 = x * x + y * y
    z = np.sqrt(np.clip(1 - r2, 0, 1))
    surf = np.clip(lum / (SURFACE_GAIN * z + 0.003), 0, 1)   # globe.globe's Lambert term, flat ground
    out = np.zeros((n, n, 4))
    out[..., :3] = surf[..., None]
    out[..., 3] = r2 < INNER * INNER
    return (out * 255 + 0.5).astype(np.uint8)


def structure(baked, n):
    """The matched grey surface (without rings) and its features."""
    g = diversity.grey_matched(surface_rgba(baked, n))
    return g, diversity.features(g)


def report_row(path, name, feats, error=None):
    return {'file': path, 'name': name, 'features': feats, 'novelty': None, 'error': error}


def _grid(cells, labels, n, cols=COLS):
    rows = (len(cells) + cols - 1) // cols
    w, h = cells[0].size if cells else (2 * n, n)
    lab = 14
    sheet = Image.new('RGB', (cols * w, rows * (h + lab)), (0, 0, 0))
    dr = ImageDraw.Draw(sheet)
    for i, (c, t) in enumerate(zip(cells, labels)):
        x, y = (i % cols) * w, (i // cols) * (h + lab)
        sheet.paste(c, (x, y))
        dr.text((x + 4, y + h + 1), t, fill=(220, 220, 220))
    return sheet


def _grey_image(g):
    v = np.nan_to_num(np.clip(np.asarray(g, float), 0, 1), nan=0.0)
    return Image.fromarray((v * 255 + 0.5).astype(np.uint8), 'L').convert('RGB')


def run(name, files, seeds, size, binary, known_dir, cell, cache_root, out_root, draw=0, first=1):
    worlds = []   # (path, name, text)
    for path in files:
        with open(path) as f:
            text = f.read()
        nm = world_name(text, os.path.splitext(os.path.basename(path))[0])
        if seeds:
            worlds += [(path, vn, vt) for vn, vt in seed_variants(text, nm, seeds)]
        else:
            worlds.append((path, nm, text))
    worlds += [(f'draw:{nm[6:]}', nm, text) for nm, text in drawn_worlds(binary, draw, first)] if draw else []
    own = {os.path.realpath(p) for p in files}
    known_files = [p for p in sorted(glob.glob(os.path.join(known_dir, '**', '*.toml'), recursive=True))
                   if os.path.realpath(p) not in own and os.path.basename(p) != 'grey.toml']

    rows, cells, greys, labels = [], [], [], []
    for path, nm, text in worlds:
        d, err = bake(text, nm, size, binary, cache_root)
        print(f'{nm}: {err or "baked"}', file=sys.stderr)
        if err:
            rows.append(report_row(path, nm, None, err))
            cells.append(cell_image(None, cell))
            greys.append(Image.new('RGB', (cell, cell)))
        else:
            g, feats = structure((d, nm), cell)
            rows.append(report_row(path, nm, feats))
            cells.append(cell_image((d, nm), cell))
            greys.append(_grey_image(g))
        label = f'{nm} {drawn_class(text)}'.strip()
        exposure = cells[-1].info.get('exposure', 1.0)
        labels.append(label + (f' ×{exposure:.2f}' if exposure < 1 else ''))
    known = []
    for path in known_files:
        with open(path) as f:
            text = f.read()
        nm = world_name(text, os.path.splitext(os.path.basename(path))[0])
        d, err = bake(text, nm, size, binary, cache_root)
        if not err:
            known.append(structure((d, nm), cell)[1])

    good = [r for r in rows if r['features'] is not None]
    if good:
        z = diversity.normalise([r['features'] for r in good] + known)
        mine, ref = z[:len(good)], z[len(good):]
        # against the known worlds; a sheet of known worlds alone, each
        # against the nearest other on it
        nov = diversity.novelty(mine, ref) if len(ref) else diversity.nearest_other(mine)
        for r, v in zip(good, nov):
            r['novelty'] = float(v)
        spread = diversity.spread(mine)
    else:
        spread = 0.0

    out = os.path.join(out_root, name)
    os.makedirs(out, exist_ok=True)
    _grid(cells, labels, cell).save(os.path.join(out, 'sheet.png'))
    _grid(greys, labels, cell).save(os.path.join(out, 'grey.png'))
    report = {'spread': spread, 'known': len(known), 'size': size, 'worlds': rows}
    with open(os.path.join(out, 'report.json'), 'w') as f:
        json.dump(report, f, indent=1)
    keys = list(good[0]['features']) if good else []
    against = f'{len(known)} known worlds' if known else 'the nearest other world on the sheet'
    lines = [f'# {name}', '', f'Spread {spread:.3f} over {len(good)} worlds; novelty against {against}. '
             f'Bakes at {size}. Read beside sheet.png and grey.png.', '',
             '| world | novelty | ' + ' | '.join(keys) + ' |', '|---|---|' + '---|' * len(keys)]
    for r in sorted(rows, key=lambda r: -(r['novelty'] or -1)):
        if r['error']:
            lines.append(f"| {r['name']} | {r['error']} |" + ' |' * len(keys))
        else:
            nv = '-' if r['novelty'] is None else f"{r['novelty']:.2f}"
            lines.append(f"| {r['name']} | {nv} | " + ' | '.join(f"{r['features'][k]:.3g}" for k in keys) + ' |')
    with open(os.path.join(out, 'report.md'), 'w') as f:
        f.write('\n'.join(lines) + '\n')
    print(f'{out}: spread {spread:.3f}', file=sys.stderr)
    return report


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('name', help='the sheet: out/sheets/NAME/')
    ap.add_argument('worlds', nargs='*', help='world files')
    ap.add_argument('--seeds', type=int, default=0, help='each file as N worlds, seeds 1..N')
    ap.add_argument('--draw', type=int, default=0, help='add N drawn worlds (ecumene draw)')
    ap.add_argument('--first', type=int, default=1, help='the first drawn seed')
    ap.add_argument('--size', type=int, default=128, help='bake size, texels a face')
    ap.add_argument('--ecumene', default=os.path.join(ROOT, f"build-{os.environ.get('USER', 'user')}", 'ecumene'))
    ap.add_argument('--known', default=os.path.join(ROOT, 'worlds'), help='the known worlds, for novelty')
    ap.add_argument('--cell', type=int, default=192, help='globe size, px')
    a = ap.parse_args()
    if not a.worlds and not a.draw:
        ap.error('give world files, --draw N, or both')
    run(a.name, a.worlds, a.seeds, a.size, a.ecumene, a.known, a.cell,
        os.path.join(ROOT, 'out', 'sheet-cache'), os.path.join(ROOT, 'out', 'sheets'), a.draw, a.first)


if __name__ == '__main__':
    main()
