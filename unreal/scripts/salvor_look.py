"""Pictures of a mesh from several sides, for judging a generated model before and after cutting. Runs inside Blender 5.3, on the processor.

blender -b --factory-startup --python scripts/salvor_look.py -- <in.glb> <out.png> [clay]
"""
import sys
from math import cos, radians, sin
from pathlib import Path
import bpy, numpy as np
from mathutils import Vector

def light_and_shoot(out, centre, size, views, res=(520, 560), samples=24):
    """One row of pictures. views: (bearing, height angle) in degrees, 0 from the front, which is -Y."""
    sc = bpy.context.scene; sc.render.engine = 'CYCLES'; sc.cycles.device = 'CPU'; sc.cycles.samples = samples; sc.cycles.use_denoising = True
    sc.render.resolution_x, sc.render.resolution_y = res; sc.view_settings.view_transform = 'AgX'
    if not sc.world: sc.world = bpy.data.worlds.new('World')
    sc.world.use_nodes = True; bg = sc.world.node_tree.nodes['Background']; bg.inputs[0].default_value = (.55, .62, .72, 1); bg.inputs[1].default_value = .7
    cam = bpy.data.objects.new('Cam', bpy.data.cameras.new('Cam')); sc.collection.objects.link(cam); sc.camera = cam; cam.data.lens = 70; cam.data.clip_end = 100000; cam.data.clip_start = size * .01
    sun = bpy.data.objects.new('Sun', bpy.data.lights.new('Sun', 'SUN')); sc.collection.objects.link(sun); sun.data.energy = 3.2; sun.data.angle = .1
    rows = []; tmp = Path(out).with_suffix('.tmp.png')
    for az, el in views:
        a, e = radians(az), radians(el); d = Vector((sin(a) * cos(e), -cos(a) * cos(e), sin(e))); cam.location = Vector(centre) + d * size * 2.3; cam.rotation_euler = (-d).to_track_quat('-Z', 'Y').to_euler()
        s = Vector((sin(a - .7) * .8, -cos(a - .7) * .8, .75)); sun.rotation_euler = s.to_track_quat('Z', 'Y').to_euler()
        sc.render.filepath = str(tmp); bpy.ops.render.render(write_still=True); im = bpy.data.images.load(str(tmp)); px = np.empty(len(im.pixels), np.float32); im.pixels.foreach_get(px); rows.append(px.reshape(res[1], res[0], 4)); bpy.data.images.remove(im)
    A = np.hstack(rows); im = bpy.data.images.new('sheet', A.shape[1], A.shape[0]); im.pixels.foreach_set(A.ravel()); im.filepath_raw = str(out); im.file_format = 'PNG'; im.save(); tmp.unlink()
    for o in (cam, sun): bpy.data.objects.remove(o)

if __name__ == '__main__':
    src, out, *more = sys.argv[sys.argv.index('--') + 1:]
    bpy.ops.wm.read_factory_settings(use_empty=True); bpy.ops.import_scene.gltf(filepath=str(Path(src).resolve()))
    obs = [o for o in bpy.context.scene.objects if o.type == 'MESH']
    P = np.vstack([np.array([o.matrix_world @ v.co for v in o.data.vertices]) for o in obs]); lo, hi = P.min(0), P.max(0); print('BOX', lo.round(3), hi.round(3), sum(len(o.data.polygons) for o in obs))
    if 'clay' in more:
        m = bpy.data.materials.new('clay')
        for o in obs: o.data.materials.clear(); o.data.materials.append(m)
    views = [(0, 5), (35, 12), (90, 5), (145, 15), (180, 5), (270, 5), (20, 60), (0, -40)]
    Path(out).parent.mkdir(parents=True, exist_ok=True); light_and_shoot(Path(out).resolve(), (lo + hi) / 2, float((hi - lo).max()), views)
