"""Oblique fly-by of a window of a bake's height: a lit 3D view for judging landforms.

    python3 tools/oblique.py HEIGHT_equirect.png WORLD.json LON0 LAT1 WIDTH_DEG OUT
        [--exaggerate X] [--radius KM] [--frames N] [--size WxH] [--samples N]

Writes OUT.webm (the sun circling once, low, with cast shadows) and OUT-sheet.png (the
same view with the sun in the north, east, south and west). The window runs WIDTH_DEG
of longitude east from LON0 and half that in latitude south from LAT1, as the relief
crops do. The camera looks north from the south at 35 degrees down. Land is grey clay,
the sea a flat blue plane at its surface: only the shape shows. Heights are
exaggerated X times (default 40: a continent's window is thousands of km across and
its relief a few km); use the same X for everything compared. KM is the world's radius
(default 6371; the bake's world.json doesn't carry it).

A single light favours the ridges running across it; a light that turns lights every
ridge direction side-on in its turn. Renders with Blender (Cycles, CPU, 4 threads).
"""
import os
import subprocess
import sys
import tempfile

import numpy as np

if 'bpy' not in sys.modules:
    try:
        import bpy  # noqa: F401  (inside Blender)
    except ImportError:
        bpy = None
else:
    import bpy


def args_after_dashes():
    a = sys.argv
    return a[a.index('--') + 1:] if '--' in a else a[1:]


def parse(a):
    o = {'exaggerate': 40.0, 'frames': 48, 'size': (640, 360), 'samples': 32, 'radius': 6371.0}
    pos = []
    i = 0
    while i < len(a):
        if a[i] == '--exaggerate':
            o['exaggerate'] = float(a[i + 1]); i += 2
        elif a[i] == '--radius':
            o['radius'] = float(a[i + 1]); i += 2
        elif a[i] == '--frames':
            o['frames'] = int(a[i + 1]); i += 2
        elif a[i] == '--samples':
            o['samples'] = int(a[i + 1]); i += 2
        elif a[i] == '--size':
            w, h = a[i + 1].split('x'); o['size'] = (int(w), int(h)); i += 2
        else:
            pos.append(a[i]); i += 1
    return pos, o


def crop(height_png, world_json, lon0, lat1, wdeg, radius):
    """The window's heights in km, the sea's surface in km, and its size in km."""
    import json
    from PIL import Image
    Image.MAX_IMAGE_PIXELS = None
    h16 = np.asarray(Image.open(height_png)).astype(np.float64)
    if h16.ndim == 3:
        h16 = h16[..., 0]
    world = json.load(open(world_json))
    m = world['maps']['height']
    h = (m['min_m'] + h16 / 65535.0 * (m['max_m'] - m['min_m'])) / 1000
    H, W = h.shape
    x0 = int((lon0 + 180) / 360 * W)
    y0 = int((90 - lat1) / 180 * H)
    w = int(wdeg / 360 * W)
    win = h[y0:y0 + w // 2, x0:x0 + w]
    lat_c = np.radians(lat1 - wdeg / 4)
    width_km = np.radians(wdeg) * radius * np.cos(lat_c)
    height_km = np.radians(wdeg / 2) * radius
    return win, h.min(), width_km, height_km


def driver():
    pos, o = parse(sys.argv[1:])
    if len(pos) != 6:
        sys.exit(__doc__)
    height_png, world_json, lon0, lat1, wdeg, out = pos[0], pos[1], *map(float, pos[2:5]), pos[5]
    win, sea, wk, hk = crop(height_png, world_json, lon0, lat1, wdeg, o['radius'])
    with tempfile.TemporaryDirectory() as tmp:
        np.save(os.path.join(tmp, 'h.npy'), win)
        np.save(os.path.join(tmp, 'meta.npy'), np.array([sea, wk, hk]))
        frames_dir = os.path.join(tmp, 'frames')
        os.makedirs(frames_dir)
        cmd = ['blender', '-b', '--factory-startup', '-noaudio', '-P', os.path.abspath(__file__), '--', tmp,
               '--exaggerate', str(o['exaggerate']), '--frames', str(o['frames']), '--samples', str(o['samples']),
               '--size', '%dx%d' % o['size']]
        r = subprocess.run(cmd, capture_output=True, text=True)
        if r.returncode != 0 or not os.path.exists(os.path.join(tmp, 'sheet-0.png')):
            sys.stderr.write(r.stdout[-3000:] + r.stderr[-3000:])
            sys.exit('oblique: blender failed')
        subprocess.run(['ffmpeg', '-y', '-loglevel', 'error', '-framerate', '12', '-i',
                        os.path.join(frames_dir, '%04d.png'), '-c:v', 'libvpx-vp9', '-b:v', '0', '-crf', '32',
                        '-pix_fmt', 'yuv420p', out + '.webm'], check=True)
        from PIL import Image, ImageDraw
        tiles = [Image.open(os.path.join(tmp, 'sheet-%d.png' % k)).convert('RGB') for k in range(4)]
        tw, th = tiles[0].size
        sheet = Image.new('RGB', (tw * 2, th * 2))
        d = ImageDraw.Draw(sheet)
        for k, (t, name) in enumerate(zip(tiles, ['sun in the north', 'sun in the east', 'sun in the south',
                                                   'sun in the west'])):
            sheet.paste(t, ((k % 2) * tw, (k // 2) * th))
            d.text(((k % 2) * tw + 6, (k // 2) * th + 4), name, fill=(255, 230, 0))
        sheet.save(out + '-sheet.png')
    print('%s.webm, %s-sheet.png' % (out, out))


def blender_main():
    import math
    a = args_after_dashes()
    tmp = a[0]
    _, o = parse(a[1:])
    win = np.load(os.path.join(tmp, 'h.npy'))
    sea, wk, hk = np.load(os.path.join(tmp, 'meta.npy'))
    rows, cols = win.shape
    scale = 10.0 / wk   # scene units a km: the window is 10 units wide
    X = (np.arange(cols) / (cols - 1) - 0.5) * 10.0
    Y = (0.5 - np.arange(rows) / (rows - 1)) * hk * scale   # north is +Y
    is_sea = win <= sea + 0.010   # the map flattens the sea at its surface
    Z = np.where(is_sea, 0.0, (win - sea) * scale * o['exaggerate'])

    for ob in list(bpy.data.objects):
        bpy.data.objects.remove(ob, do_unlink=True)
    verts = [(float(X[i]), float(Y[j]), float(Z[j, i])) for j in range(rows) for i in range(cols)]
    faces = [(j * cols + i, j * cols + i + 1, (j + 1) * cols + i + 1, (j + 1) * cols + i)
             for j in range(rows - 1) for i in range(cols - 1)]
    mesh = bpy.data.meshes.new('land')
    mesh.from_pydata(verts, [], faces)
    mesh.update()
    for p in mesh.polygons:
        p.use_smooth = True
    land = bpy.data.objects.new('land', mesh)
    bpy.context.scene.collection.objects.link(land)
    clay = bpy.data.materials.new('clay')
    clay.use_nodes = True
    bsdf = clay.node_tree.nodes['Principled BSDF']
    bsdf.inputs['Base Color'].default_value = (0.55, 0.55, 0.53, 1)
    bsdf.inputs['Roughness'].default_value = 0.9
    land.data.materials.append(clay)

    bpy.ops.mesh.primitive_plane_add(size=1, location=(0, 0, 0.0005))
    water = bpy.context.active_object
    water.scale = (10.0, float(hk * scale), 1)
    wm = bpy.data.materials.new('sea')
    wm.use_nodes = True
    wb = wm.node_tree.nodes['Principled BSDF']
    wb.inputs['Base Color'].default_value = (0.08, 0.17, 0.35, 1)
    wb.inputs['Roughness'].default_value = 0.6
    water.data.materials.append(wm)

    scene = bpy.context.scene
    world = bpy.data.worlds.new('sky')
    scene.world = world
    world.use_nodes = True
    world.node_tree.nodes['Background'].inputs['Color'].default_value = (0.55, 0.62, 0.75, 1)
    world.node_tree.nodes['Background'].inputs['Strength'].default_value = 0.25

    sun_data = bpy.data.lights.new('sun', 'SUN')
    sun_data.energy = 3.0
    sun_data.angle = math.radians(0.6)
    sun = bpy.data.objects.new('sun', sun_data)
    scene.collection.objects.link(sun)

    cam_data = bpy.data.cameras.new('cam')
    cam_data.lens = 50
    cam = bpy.data.objects.new('cam', cam_data)
    scene.collection.objects.link(cam)
    scene.camera = cam
    elev = math.radians(35)
    half_w = 5.0
    dist = 1.25 * half_w / math.tan(math.atan(36 / 2 / cam_data.lens)) / 1.0
    cam.location = (0, -dist * math.cos(elev), dist * math.sin(elev))
    cam.rotation_euler = (math.pi / 2 - elev, 0, 0)

    scene.render.engine = 'CYCLES'
    scene.cycles.device = 'CPU'
    scene.cycles.samples = o['samples']
    scene.cycles.use_denoising = True
    scene.render.threads_mode = 'FIXED'
    scene.render.threads = 4
    scene.render.resolution_x, scene.render.resolution_y = o['size']
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = 'PNG'
    scene.view_settings.view_transform = 'Standard'

    sun_elev = math.radians(25)

    def aim(azimuth_deg):
        # A sun light shines along its -Z: turn it to come from `azimuth` (0 north, 90 east).
        az = math.radians(azimuth_deg)
        sun.rotation_euler = (math.pi / 2 - sun_elev, 0, math.pi - az)

    def shot(path):
        scene.render.filepath = path
        bpy.ops.render.render(write_still=True)

    for k, az in enumerate([0, 90, 180, 270]):
        aim(az)
        shot(os.path.join(tmp, 'sheet-%d.png' % k))
    n = o['frames']
    for f in range(n):
        aim(360.0 * f / n)
        shot(os.path.join(tmp, 'frames', '%04d.png' % f))


if bpy is not None:
    blender_main()
elif __name__ == '__main__':
    driver()
