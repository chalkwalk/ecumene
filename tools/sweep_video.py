#!/usr/bin/env python3
"""A video of one world swept along one key: `ecumene sweep --frames`, each
step rendered as a lit globe (tools/globe.py) with its value and climate
written under it, joined by ffmpeg into an MP4.

    tools/sweep_video.py WORLD.toml KEY FROM TO OUT.mp4 [--steps 30] [--size 512]
                         [--hold-history] [--lon 0] [--bare] [--fps 6]

--hold-history keeps the world file's own terrain in every frame (its history
baked once), so only what the climate touches changes, and each frame costs
seconds instead of a minute.
"""
import argparse
import os
import re
import subprocess
import sys
import tempfile

from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('world')
    ap.add_argument('key')
    ap.add_argument('lo', type=float)
    ap.add_argument('hi', type=float)
    ap.add_argument('out')
    ap.add_argument('--steps', type=int, default=30)
    ap.add_argument('--size', type=int, default=512)
    ap.add_argument('--globe', type=int, default=720, help='globe size in pixels')
    ap.add_argument('--hold-history', action='store_true')
    ap.add_argument('--lon', type=float, default=0.0)
    ap.add_argument('--bare', action='store_true', help='the ground alone, no clouds or air')
    ap.add_argument('--fps', type=float, default=6)
    ap.add_argument('--ecumene', default=os.path.join(ROOT, 'build-' + os.environ.get('USER', ''), 'ecumene'))
    a = ap.parse_args()

    work = tempfile.mkdtemp(prefix='sweep-', dir=os.path.dirname(os.path.abspath(a.out)) or '.')
    frames = os.path.join(work, 'maps')
    cmd = [a.ecumene, 'sweep', a.world, a.key, str(a.lo), str(a.hi), '--steps', str(a.steps), '--size',
           str(a.size), '--frames', frames]
    if a.hold_history:
        cmd.append('--hold-history')
    log = subprocess.run(cmd, capture_output=True, text=True)
    if log.returncode != 0:
        sys.exit(log.stderr)
    # "step  3/30  0.8517  change  1.23/255  mean 262 K, ice 48%, land ice 0.21 km"
    notes = {}
    for line in log.stderr.splitlines():
        m = re.match(r'step\s+(\d+)/\d+\s+(\S+)\s+change\s+\S+\s+(.*)', line)
        if m:
            notes[int(m.group(1)) - 1] = (m.group(2), m.group(3).strip())

    name = None
    font = ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf', max(14, a.globe // 34))
    pngs = os.path.join(work, 'png')
    os.makedirs(pngs)
    for i in range(a.steps):
        d = os.path.join(frames, '%03d' % i)
        if name is None:
            name = next(f for f in os.listdir(d) if f.endswith('_albedo_equirect.png'))[:-len('_albedo_equirect.png')]
        g = os.path.join(work, 'globe.png')
        cmd = [sys.executable, os.path.join(ROOT, 'tools', 'globe.py'), d, name, g, '--size', str(a.globe),
               '--lon', str(a.lon)]
        if a.bare:
            cmd.append('--bare')
        subprocess.run(cmd, check=True)
        globe = Image.open(g).convert('RGBA')
        pad = font.size * 3
        frame = Image.new('RGBA', (a.globe, a.globe + pad), (0, 0, 0, 255))
        frame.alpha_composite(globe, (0, 0))
        value, note = notes.get(i, ('', ''))
        note = note.split(', surface')[0]   # the veil's share: the same in every frame
        m = re.match(r'mean (\d+) K', note)
        if m:
            note = note.replace(m.group(0), f'mean {m.group(1)} K ({int(m.group(1)) - 273} C)')
        try:
            value = f'{float(value):.3g}'
        except ValueError:
            pass
        draw = ImageDraw.Draw(frame)
        draw.text((font.size, a.globe + font.size // 3), f'{a.key} = {value}', fill=(255, 255, 255), font=font)
        draw.text((font.size, a.globe + font.size * 3 // 2), note, fill=(200, 200, 200), font=font)
        frame.convert('RGB').save(os.path.join(pngs, '%03d.png' % i))
        print(f'frame {i + 1}/{a.steps}  {value}  {note}', file=sys.stderr)

    # Each frame held, then the sweep played back down again: a loop.
    subprocess.run(['ffmpeg', '-y', '-loglevel', 'error', '-framerate', str(a.fps), '-i',
                    os.path.join(pngs, '%03d.png'), '-vf', 'pad=ceil(iw/2)*2:ceil(ih/2)*2', '-c:v', 'libx264',
                    '-pix_fmt', 'yuv420p', '-crf', '18', a.out], check=True)
    print(f'{a.out}: {a.steps} frames; maps and frames kept in {work}', file=sys.stderr)


if __name__ == '__main__':
    main()
