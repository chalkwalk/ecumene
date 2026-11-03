#!/usr/bin/env python3
"""Writes tests/data/ring_reference.txt from fluid_advect's tools/rings.py itself.

Each line: a name, the description given (key=value, as new_planet.py reads it, with
the seed), then what make() would write: an FNV-1a 64 hash of the texture's RGBA
bytes, and the ring's radii, Roche limit and ice. The cases are every ringed
description in fluid_advect's planets/desc and planets/gen, and a few variations that
reach the branches those miss (ringlets, arcs, a hot ring, set ice, a large seed).

    python3 tests/data/make_ring_reference.py /home/programming/fluid_advect > tests/data/ring_reference.txt
"""
import pathlib
import random
import sys

FA = pathlib.Path(sys.argv[1])
sys.path.insert(0, str(FA / 'tools'))
import new_planet  # noqa: E402
import rings  # noqa: E402

import numpy as np  # noqa: E402


def fnv(data):
    h = 0xcbf29ce484222325
    for b in data:
        h = ((h ^ b) * 0x100000001b3) & 0xffffffffffffffff
    return h


def case(name, desc):
    d = {k: p[0] for k, p in new_planet.PARAMS.items()} | desc
    seed = int(d['seed'])
    rng = random.Random(seed * 7919 + 13)
    r, tau, albedo, info = rings.ring(d, rng, tight=True)
    img = rings.rgba(*rings.round_the_ring(d, rng, r, tau, albedo, info))
    data = (img * 255 + 0.5).astype(np.uint8).tobytes()
    given = ','.join(f'{k}={v!r}' for k, v in sorted(desc.items()) if k != 'family')
    w = info['window']
    print(f"{name} {given} | {fnv(data):016x} {info['inner']!r} {info['outer']!r} {info['roche']!r} "
          f"{info['ice']!r} {w[0]!r} {w[1]!r}")


paths = sorted((FA / 'planets/desc').glob('*.planet')) + sorted((FA / 'planets/gen').glob('*.planet'))
ringed = []
for p in paths:
    desc = new_planet.read_description(p)
    if desc.get('rings', 0) >= 1:
        ringed.append((p.stem, desc))
        case(p.stem, desc)
base = dict(ringed[0][1]) if ringed else {'rings': 1.0, 'seed': 1.0}
variants = {
    'v_ringlets': {'ring_fill': 0.1, 'ring_count': 20.0, 'ring_arcs': 3.0},
    'v_many_arcs': {'ring_fill': 0.0, 'ring_count': 40.0, 'ring_arcs': 6.0, 'seed': 5.0},
    'v_hot': {'temperature': 1400.0},
    'v_ice': {'ring_ice': 0.3, 'temperature': 900.0, 'ring_stain': 1.0},
    'v_bigseed': {'seed': 900001.0, 'ring_moons': 9.0, 'ring_moon_mass': 5e-6},
    'v_slow': {'rotation_h': 40.0, 'ring_spokes': 1.0, 'ring_dust': 0.6},
}
for name, extra in variants.items():
    case(name, base | extra)
