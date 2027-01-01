"""Offline look at a hound mesh. Run with Blender in the background.
blender -b -P scripts/hound_view.py -- <file.glb|file.blend> <out_prefix> [view ...]
Views: side, front, back, top, quarter, rear, under, head. Nothing here ships."""
import bpy, sys, math, os
from mathutils import Vector
args = sys.argv[sys.argv.index('--') + 1:]
SRC, OUT, names = args[0], args[1], args[2:]
VIEWS = {  # direction from the target to the camera, hound faces +X
    'side': (0, -1, .08), 'left': (0, 1, .08), 'front': (1, 0, .05), 'back': (-1, 0, .1), 'top': (.001, 0, 1), 'under': (.3, -.3, -1),
    'quarter': (1, -.95, .45), 'rear': (-1, -.9, .5), 'head': (1, -.8, .25)}
if SRC.endswith('.blend'):
    bpy.ops.wm.open_mainfile(filepath=SRC)
else:
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=SRC)


def setup(size=900):
    s = bpy.context.scene
    s.render.engine = 'BLENDER_EEVEE'
    s.render.resolution_x, s.render.resolution_y, s.render.resolution_percentage = int(size * 1.35), size, 100
    s.view_settings.view_transform = 'AgX'
    w = bpy.data.worlds.new('sky'); s.world = w
    b = next(n for n in w.node_tree.nodes if n.type == 'BACKGROUND')
    b.inputs['Color'].default_value, b.inputs['Strength'].default_value = (.55, .6, .66, 1), .7
    for d, e, c in (((-.6, -.7, -.9), 4.5, (1, .9, .76)), ((.5, .9, -.3), 1.6, (.6, .75, 1))):
        l = bpy.data.objects.new('sun', bpy.data.lights.new('sun', 'SUN')); l.data.energy, l.data.color, l.data.angle = e, c, .05
        l.rotation_euler = Vector(d).to_track_quat('-Z', 'Y').to_euler(); s.collection.objects.link(l)


def bounds(obs):
    pts = [o.matrix_world @ Vector(c) for o in obs for c in o.bound_box]
    return Vector(map(min, zip(*pts))), Vector(map(max, zip(*pts)))


def shoot(name, lo, hi, path):
    s = bpy.context.scene
    cam = s.camera or bpy.data.objects.new('cam', bpy.data.cameras.new('cam'))
    if cam.name not in s.collection.objects: s.collection.objects.link(cam)
    s.camera = cam; cam.data.type = 'ORTHO'
    c, d = (lo + hi) / 2, Vector(VIEWS[name]).normalized()
    size = (hi - lo).length
    if name == 'head':
        c = Vector((hi.x - (hi.x - lo.x) * .17, c.y, lo.z + (hi.z - lo.z) * .55)); size *= .5
    cam.rotation_euler = (-d).to_track_quat('-Z', 'Y').to_euler()
    cam.location, cam.data.ortho_scale, cam.data.clip_end = c + d * size * 2, size * 1.02, size * 6
    s.render.filepath = path; bpy.ops.render.render(write_still=True)


if __name__ == '__main__':
    obs = [o for o in bpy.data.objects if o.type == 'MESH' and not o.hide_render]
    for o in obs: print('MESH', o.name, len(o.data.vertices), len(o.data.polygons), [m.name for m in o.data.materials if m])
    setup(); lo, hi = bounds(obs); print('BOUNDS', tuple(lo), tuple(hi))
    for n in names or ('side', 'quarter'): shoot(n, lo, hi, f'{os.path.abspath(OUT)}_{n}.png')
