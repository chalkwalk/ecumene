#!/usr/bin/env python3
"""The website's gallery: a lit globe of each world in WORLDS, its file, and the page.

    tools/gallery.py ECUMENE BAKES      # BAKES: a folder for the bakes (about 50 MB each); one there is used again

Writes website/docs/gallery.md, website/static/gallery/NAME.toml, website/static/img/gallery/NAME.jpg and the
montage website/static/img/hero.jpg (and the site's icon and card), and the manual's pictures in
website/static/img/manual/: the world its "Making a world" page describes, that world with other light and other
seeds, and one world's maps laid out. (blender-glb.jpg there is made with tools/glb_preview.py.) Needs numpy and Pillow. To show the worlds as
a newer look draws them, give an empty BAKES. Each bake takes a minute or few.
"""
import glob
import json
import os
import shutil
import subprocess
import sys
from multiprocessing import Pool

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import globe
import numpy as np
from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SITE = ROOT + '/website'
SIZE = 900
LIGHTS = (0.7, 1.15, 1.5)
BARE = {'neptune'}   # drawn without their ring: it is too faint to see, and shrinks the globe

# name, world file or seed, longitude and tilt (radians), title, what the picture shows; the hero's twelve are marked *
WORLDS = [
    ('earth-like', 'worlds/twins/earth_twin.toml', 0.6, 0.3, 'Earth\'s twin*', "Earth's size, warmth, air and water, and continents of its own."),
    ('jungle', 'worlds/catalogue/jungle.toml', 0.6, 0.3, 'Jungle', 'A warm, wet world larger than Earth, under heavy cloud.'),
    ('wet', 12, 0.6, 0.3, 'Drawn from seed 12*', 'Seas, storms, and continents dry in the middle.'),
    ('eyeball', 'worlds/catalogue/eyeball.toml', 0.6, 0.3, 'Eyeball*', 'One face always to a red star: open sea and dark red plants by day, ice for ever by night.'),
    ('ocean', 'worlds/catalogue/ocean.toml', 2.7, 0.3, 'Ocean', 'A world sea, with a few islands.'),
    ('snowball', 'worlds/catalogue/snowball.toml', 0.6, 0.3, 'Snowball', 'Too little light: seas frozen from pole to pole, blue where the wind sweeps the snow away.'),
    ('desert', 'worlds/catalogue/desert.toml', 4.8, 0.3, 'Desert*', 'Warm and nearly dry: sand, bare rock and the last of its seas.'),
    ('dusty', 17, 4.8, 0.3, 'Drawn from seed 17*', 'Thin air, rust-red dust, and frost at the poles.'),
    ('mars', 'worlds/rocky/mars.toml', 4.8, 0.3, 'A world like Mars', "Mars's size, light and iron: dust over dark lava, and old craters."),
    ('moon', 'worlds/rocky/moon.toml', 2.7, 0.3, 'A world like the Moon*', 'Airless and old: craters on craters, and dark lava in the largest.'),
    ('volcanic', 18, 0.6, 0.3, 'Drawn from seed 18', 'A small world never short of eruptions, its dark flows over older ground.'),
    ('io', 'worlds/rocky/io.toml', 4.8, 0.3, 'A world like Io*', 'Kneaded by tides: sulphur frost and volcanoes, and no crater left.'),
    ('lava', 'worlds/catalogue/lava.toml', 4.8, 0.3, 'Lava*', 'So near its star that the crust keeps breaking.'),
    ('europa', 'worlds/rocky/europa.toml', 0.6, 0.3, 'A world like Europa*', 'A young shell of ice over an ocean, cracked by tides and broken where it is thin.'),
    ('pluto', 'worlds/rocky/pluto.toml', 2.7, 0.3, 'A world like Pluto', 'Frosts far from the sun, reddened where they are old.'),
    ('jupiter', 'worlds/giants/jupiter.toml', 4.8, 0.3, 'A giant like Jupiter*', 'Ammonia cloud in bands, and one great storm.'),
    ('saturn', 'worlds/giants/saturn.toml', 0.6, 0.35, 'A giant like Saturn*', 'Soft bands under haze, and broad rings of ice.'),
    ('neptune', 'worlds/giants/neptune.toml', 4.8, 0.3, 'A giant like Neptune', 'Small, cold and blue with methane. (Its ring is too faint to draw here.)'),
    ('cold-giant', 22, 0.6, 0.3, 'Drawn from seed 22', 'A pale giant, its bands stirred by eddies.'),
    ('hot-giant', 'worlds/catalogue/hot_jupiter.toml', 4.8, 0.3, 'Hot giant*', 'So close to its star that rock is its cloud, and the heat beneath glows where it parts.'),
    ('ringed-ocean', 'worlds/catalogue/ringed_ocean.toml', 4.8, 0.35, 'Ringed sea world', 'Living worlds may have rings too.'),
]


def world_file(source, name):
    path = f'{SITE}/static/gallery/{name}.toml'
    if isinstance(source, int):
        subprocess.run([ECUMENE, 'draw', str(source), '-o', path], check=True)
    else:
        shutil.copyfile(f'{ROOT}/{source}', path)
    return path


def picture(job):
    name, lon, tilt, bake = job
    meta_path, = glob.glob(f'{bake}/*_world.json')
    world, meta = os.path.basename(meta_path)[:-len('_world.json')], json.load(open(meta_path))
    draw = globe.ringed if 'ring' in meta['maps'] and name not in BARE else globe.globe
    img = draw(bake, world, n=SIZE, lon0=lon, tilt=tilt)
    black = Image.new('RGB', img.size)
    black.paste(img, (0, 0), img)
    black.save(f'{SITE}/static/img/gallery/{name}.jpg', quality=88)


def bake_once(path, bake):
    if not glob.glob(f'{bake}/*_world.json'):
        subprocess.run([ECUMENE, 'bake', path, '--size', '512', '--no-exr', '-o', bake], check=True)


def lit(bake, n, lon=0.6):
    world = os.path.basename(glob.glob(f'{bake}/*_world.json')[0])[:-len('_world.json')]
    return globe.globe(bake, world, n=n, lon0=lon, tilt=0.3)


def strip(pictures, words, path, gap=12, foot=44):
    n = pictures[0].width
    out = Image.new('RGB', (len(pictures) * (n + gap) + gap, n + 2 * gap + foot))
    draw, font = ImageDraw.Draw(out), ImageFont.load_default(24)
    for i, (img, text) in enumerate(zip(pictures, words)):
        x = gap + i * (n + gap)
        out.paste(img, (x, gap), img if img.mode == 'RGBA' else None)
        draw.text((x + n // 2, n + gap + foot // 2), text, fill=(225, 220, 215), font=font, anchor='mm')
    out.save(path, quality=88)


def manual():
    """The manual's pictures: its example world, that world under other light and from other seeds, and a world's maps."""
    img = f'{SITE}/static/img/manual'
    os.makedirs(img, exist_ok=True)
    example = open(f'{SITE}/docs/worlds.md').read().split('```toml\n')[1].split('```')[0]
    light, seed = 'insolation = 0.9 ', 'seed = 7'
    assert light in example and seed in example

    def variant(name, text):
        os.makedirs(BAKES, exist_ok=True)
        path = f'{BAKES}/{name}.toml'
        open(path, 'w').write(text)
        bake_once(path, f'{BAKES}/{name}')
        return f'{BAKES}/{name}'
    haven = variant('haven', example)
    suns = [(k, variant(f'sun{k}', example.replace(light, f'insolation = {k} '))) for k in LIGHTS]
    seeds = [(k, variant(f'seed{k}', example.replace(seed, f'seed = {k}'))) for k in (8, 9)]
    lit_haven = lit(haven, 900)
    black = Image.new('RGB', lit_haven.size)
    black.paste(lit_haven, (0, 0), lit_haven)
    black.save(f'{img}/haven.jpg', quality=88)
    row = sorted(suns + [(0.9, haven)])
    strip([lit(b, 380) for _, b in row], [f'insolation = {k}' for k, _ in row], f'{img}/light.jpg')
    row = [(7, haven)] + seeds
    strip([lit(b, 380) for _, b in row], [f'seed = {k}' for k, _ in row], f'{img}/seeds.jpg')

    bake, world = f'{BAKES}/earth-like', 'earth_twin'
    w, h, gap, foot = 620, 310, 12, 40
    sheet = Image.new('RGB', (2 * w + 3 * gap, 3 * (h + foot) + gap))
    draw, font = ImageDraw.Draw(sheet), ImageFont.load_default(24)
    for i, name in enumerate(('albedo', 'normal', 'height', 'orm', 'clouds', 'detail_mask')):
        a = Image.open(f'{bake}/{world}_{name}_equirect.png')
        if name == 'height':        # 16 bits
            a = Image.fromarray((np.asarray(a, float) / 257).astype(np.uint8))
        elif name == 'normal':      # a globe's true slopes are gentle: eight times steeper here, to be seen in a small picture
            v = (np.asarray(a.convert('RGB'), float) / 127.5 - 1) * (8, 8, 1)
            v /= np.linalg.norm(v, axis=-1, keepdims=True)
            a, name = Image.fromarray(((v + 1) * 127.5).astype(np.uint8)), 'normal (slopes x 8, to show here)'
        elif name == 'clouds':      # its cover, white on black
            a = a.convert('RGBA').getchannel('A')
        elif name == 'detail_mask':  # rock, soil, ice; grass, in alpha, as yellow-green
            m = np.asarray(a.convert('RGBA'), float)
            a = Image.fromarray(np.clip(m[..., :3] + m[..., 3:] * (0.6, 0.8, 0.1), 0, 255).astype(np.uint8))
        x, y = gap + i % 2 * (w + gap), gap + i // 2 * (h + foot)
        sheet.paste(a.convert('RGB').resize((w, h), Image.LANCZOS), (x, y))
        draw.text((x + w // 2, y + h + foot // 2 - 4), name, fill=(225, 220, 215), font=font, anchor='mm')
    sheet.save(f'{img}/maps.jpg', quality=88)


def main():
    jobs = []
    for d in ('gallery', 'img/gallery'):
        os.makedirs(f'{SITE}/static/{d}', exist_ok=True)
    for name, source, lon, tilt, *_ in WORLDS:
        path, bake = world_file(source, name), f'{BAKES}/{name}'
        bake_once(path, bake)
        jobs.append((name, lon, tilt, bake))
    with Pool(4) as pool:
        pool.map(picture, jobs)

    page = ['---\nsidebar_position: 7\n---\n\n# Gallery\n\n'
            'Worlds Ecumene has made, lit by one sun and drawn from their maps alone. None was retouched, and none\n'
            'holds any photograph of a real planet. Each is made again from the file beside it:\n\n'
            '```bash\nbuild/ecumene bake jungle.toml --size 512\n```\n']
    for name, source, _, _, title, text in WORLDS:
        title = title.rstrip('*')
        seed = f' Nobody described it: it is `ecumene draw {source}`.' if isinstance(source, int) else ''
        page.append(f'\n## {title}\n\n![{title}: {text}](/img/gallery/{name}.jpg)\n\n{text}{seed}\n\n'
                    f'[The world file](pathname:///gallery/{name}.toml)\n')
    open(f'{SITE}/docs/gallery.md', 'w').write(''.join(page))

    best = [w[0] for w in WORLDS if w[4].endswith('*')]
    side, across = 400, 4
    hero = Image.new('RGB', (side * across, side * (len(best) // across)))
    for i, name in enumerate(best):
        img = Image.open(f'{SITE}/static/img/gallery/{name}.jpg').resize((side - 24, side - 24), Image.LANCZOS)
        hero.paste(img, (i % across * side + 12, i // across * side + 12))
    hero.save(f'{SITE}/static/img/hero.jpg', quality=88)
    card = Image.new('RGB', (1200, 630))
    card.paste(hero.resize((840, 630), Image.LANCZOS), (180, 0))
    card.save(f'{SITE}/static/img/social-card.jpg', quality=88)

    name, lon, tilt, bake = next(j for j in jobs if j[0] == 'earth-like')
    world = os.path.basename(glob.glob(f'{bake}/*_world.json')[0])[:-len('_world.json')]
    logo = globe.globe(bake, world, n=512, lon0=lon, tilt=tilt).resize((256, 256), Image.LANCZOS)
    logo.save(f'{SITE}/static/img/logo.png')
    logo.save(f'{SITE}/static/img/favicon.ico', sizes=[(16, 16), (32, 32), (48, 48)])


if __name__ == '__main__':
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    ECUMENE, BAKES = sys.argv[1:]
    main()
    manual()
