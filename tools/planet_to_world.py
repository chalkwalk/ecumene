#!/usr/bin/env python3
"""fluid_advect's gas giant descriptions (.planet) as Ecumene world files.

    tools/planet_to_world.py FLUID_ADVECT/planets/desc/jupiter.planet worlds/giants/

The body's size, day and gravity become body.*; the rest giant.*. Ring
parameters are left out (rings are not lifted yet) and listed in a comment.
"""
import pathlib
import sys

BODY = {'radius_km': 'body.radius_km', 'rotation_h': 'body.rotation_hours', 'gravity': 'body.gravity'}
COUNTS = {'jets', 'vortices', 'storms', 'outbreaks', 'dark_spots', 'wave_trains', 'wave_number',
          'polar_north', 'polar_south'}


def convert(path, out_dir):
    body, giant, rings, seed, notes = {}, {}, [], 1, []
    for line in path.read_text().splitlines():
        text, _, comment = line.partition('#')
        if comment.strip() and not text.strip():
            notes.append(comment.strip())
        if not text.strip():
            continue
        k, v = (s.strip() for s in text.split('='))
        if k == 'seed':
            seed = int(float(v))
        elif k == 'family':
            giant[k] = f'"{v}"'
        elif k.startswith('ring') or k == 'rings':
            rings.append(f'{k} = {v}')
        else:
            x = float(v)
            val = str(int(x)) if k in COUNTS and x == int(x) else repr(x)
            (body if k in BODY else giant)[BODY.get(k, k)] = val
    lines = [f'# {path.stem}, from fluid_advect planets/{path.parent.name}/{path.name} (6f601ac).']
    lines += [f'# {n}' for n in notes]
    if rings:
        lines.append('# Not yet lifted: ' + ', '.join(rings))
    lines += ['look = 1', f'seed = {seed}', f'name = "{path.stem}"', '', '[body]']
    lines += [f'{k.split(".")[1]} = {v}' for k, v in body.items()]
    lines += ['', '[giant]'] + [f'{k} = {v}' for k, v in giant.items()]
    (out_dir / f'{path.stem}.toml').write_text('\n'.join(lines) + '\n')


out = pathlib.Path(sys.argv[-1])
out.mkdir(parents=True, exist_ok=True)
for p in sys.argv[1:-1]:
    convert(pathlib.Path(p), out)
