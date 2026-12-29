#!/usr/bin/env python3
"""Pictures of a planet's .glb (`ecumene bake --glb`), by Blender's path tracer.

It opens the one file a game would, and nothing else: what shows here is what the
export holds. tools/globe.py draws from the loose maps, and is quicker.

    /home/programming/tools/blender-hip -b --factory-startup -P tools/glb_preview.py -- \\
        OUT_DIR PLANET.glb [PLANET.glb ...] [--size 1024] [--samples 48] [--lon 0] [--tilt 0] [--sun X,Y,Z] [--zoom 1]

--sun is the direction to the star as the viewer sees it (x right, y up, z toward
them); --lon and --tilt, degrees, turn the globe; --zoom above 1 comes closer.
"""
import argparse
import math
import os
import sys

import bpy
from mathutils import Matrix, Vector


def view(lon, tilt):
    """The camera's axes (right, up, toward it) in Blender's frame (+Z north)."""
    a, t = math.radians(lon), math.radians(tilt)
    toward = Vector((math.sin(a) * math.cos(t), -math.cos(a) * math.cos(t), math.sin(t)))
    right = Vector((math.cos(a), math.sin(a), 0))
    return right, toward.cross(right), toward


def render(path, out, o):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=os.path.abspath(path))
    s = bpy.context.scene
    ring = max((max(abs(c) for c in ob.dimensions) for ob in s.objects if ob.type == 'MESH' and ob.name.startswith('ring')), default=0)
    right, up, toward = view(o.lon, o.tilt)
    cam = bpy.data.objects.new('camera', bpy.data.cameras.new('camera'))
    cam.data.type = 'ORTHO'
    cam.data.ortho_scale = max(2 / 0.9, 1.05 * ring) / o.zoom
    cam.data.clip_end = 100
    cam.matrix_world = Matrix.Translation(toward * 20) @ Matrix((right, up, toward)).transposed().to_4x4()
    s.collection.objects.link(cam)
    s.camera = cam
    x, y, z = (float(v) for v in o.sun.split(','))
    to_sun = (right * x + up * y + toward * z).normalized()
    sun = bpy.data.objects.new('sun', bpy.data.lights.new('sun', 'SUN'))
    sun.data.energy = o.gain * math.pi   # a white surface facing it shows `gain`
    sun.data.angle = math.radians(0.53)
    sun.rotation_euler = to_sun.to_track_quat('Z', 'Y').to_euler()
    s.collection.objects.link(sun)
    s.world = bpy.data.worlds.new('space')
    s.world.use_nodes = True
    s.world.node_tree.nodes['Background'].inputs[0].default_value = (0, 0, 0, 1)
    for ob in s.objects:
        if ob.type == 'MESH':
            for p in ob.data.polygons:
                p.use_smooth = True
    s.render.engine = 'CYCLES'
    s.cycles.samples = o.samples
    s.cycles.use_denoising = False   # it would smear the maps' fine texture
    s.cycles.max_bounces = 4
    s.cycles.transparent_max_bounces = 8
    s.render.threads_mode = 'FIXED'
    s.render.threads = 6
    s.render.resolution_x = s.render.resolution_y = o.size
    s.view_settings.view_transform = 'Standard'
    s.render.image_settings.file_format = 'PNG'
    s.render.filepath = out
    bpy.ops.render.render(write_still=True)


def main():
    p = argparse.ArgumentParser()
    p.add_argument('out')
    p.add_argument('glb', nargs='+')
    p.add_argument('--size', type=int, default=1024)
    p.add_argument('--samples', type=int, default=48)
    p.add_argument('--lon', type=float, default=0)
    p.add_argument('--tilt', type=float, default=0)
    p.add_argument('--sun', default='-0.55,0.35,0.75')
    p.add_argument('--gain', type=float, default=2.2)
    p.add_argument('--zoom', type=float, default=1)
    o = p.parse_args(sys.argv[sys.argv.index('--') + 1:])
    os.makedirs(o.out, exist_ok=True)
    for path in o.glb:
        out = os.path.abspath(os.path.join(o.out, os.path.splitext(os.path.basename(path))[0] + '.png'))
        render(path, out, o)
        print('wrote', out)


main()
