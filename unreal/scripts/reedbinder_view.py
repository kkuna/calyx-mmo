"""Offline look at the Reedbinder in the poses reedbinder_check.py --poses writes. Nothing here ships.

blender -b --factory-startup --python scripts/reedbinder_view.py -- <out_dir> [pose ...] [--cam path|wide|front|flank|close]

Poses the real FBX bone by bone with the same arithmetic as Reedbinder.cpp, in plain colours, standing in its creek
with a hunter-sized figure on the bank. For light and materials, look in Unreal.
"""
import json, math, sys
from pathlib import Path
import bpy, numpy as np
from mathutils import Matrix, Vector
ART = Path(__file__).resolve().parents[1] / 'assets/reedbinder'; args = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
cam_name = args[args.index('--cam') + 1] if '--cam' in args else 'path'; args = [a for i, a in enumerate(args) if a != '--cam' and (i == 0 or args[i - 1] != '--cam')]
SITE, YAW, SCALE, WATER = (3330, -1100), 195, 1.45, -95
def local(x, y, z):
    """Unreal world to this scene: the component's own space with Y flipped."""
    c, s = math.cos(math.radians(YAW)), math.sin(math.radians(YAW)); dx, dy = (x - SITE[0]) / SCALE, (y - SITE[1]) / SCALE; return Vector((dx * c + dy * s, dx * s - dy * c, (z - WATER) / SCALE))
VISIT = {'watch': (6.5, 2.0), 'bend': (3.9, 1.1), 'holding': (5.5, 2.5)}  # where reedbinder_check.py stands its visitor, in the rig's metres
CAMS = {'wide': ((2750, 80, 190), (3020, -1120, 60), 62), 'path': ((2560, -1010, 130), (3240, -1090, 40), 50), 'front': ((2700, -1290, 60), (3250, -1110, 50), 50), 'flank': ((3130, -480, 60), (3240, -1080, 30), 50), 'close': ((2900, -860, 70), (3140, -1060, 20), 55)}

poses = json.loads((ART / 'qa/poses.json').read_text()); surf = json.loads((ART / 'export/machine.json').read_text())['surfaces']
bpy.ops.wm.read_factory_settings(use_empty=True); u = bpy.context.scene.unit_settings; u.system = 'METRIC'; u.scale_length = 0.01; bpy.ops.import_scene.fbx(filepath=str(ART / 'import/SKM_Reedbinder.fbx'), use_custom_normals=True)
ob = next(o for o in bpy.data.objects if o.type == 'MESH'); rig = next(o for o in bpy.data.objects if o.type == 'ARMATURE'); me = ob.data
def paint(name, color, rough=.6, metal=0, glow=0, alpha=1):
    m = bpy.data.materials.new(name); b = next(n for n in m.node_tree.nodes if n.type == 'BSDF_PRINCIPLED'); b.inputs['Base Color'].default_value = (*color, 1); b.inputs['Roughness'].default_value = rough; b.inputs['Metallic'].default_value = metal; b.inputs['Alpha'].default_value = alpha
    b.inputs['Emission Color'].default_value = (*color, 1); b.inputs['Emission Strength'].default_value = glow * 3; return m
me.materials.clear()
for s in surf: me.materials.append(paint(s['name'], s['color'], s['rough'], s['metal'], s['glow']))
uv = np.empty(len(me.loops) * 2, np.float32); me.uv_layers[1].data.foreach_get('uv', uv); me.polygons.foreach_set('material_index', np.round(1 - uv.reshape(-1, 2)[::3, 1]).astype(np.int32)); me.update()

s = bpy.context.scene; s.render.engine = 'BLENDER_EEVEE'; s.render.resolution_x, s.render.resolution_y = 1100, 780; s.view_settings.view_transform = 'AgX'; s.view_settings.look = 'AgX - Medium High Contrast'
w = bpy.data.worlds.new('sky'); s.world = w; b = next(n for n in w.node_tree.nodes if n.type == 'BACKGROUND'); b.inputs['Color'].default_value, b.inputs['Strength'].default_value = (.5, .6, .72, 1), .8
for d, e, c in (((.5, .75, -.55), 4.2, (1, .86, .66)), ((-.4, -.6, -.4), .8, (.6, .75, 1))):
    l = bpy.data.objects.new('sun', bpy.data.lights.new('sun', 'SUN')); l.data.energy, l.data.color = e, c; l.rotation_euler = Vector(d).to_track_quat('-Z', 'Y').to_euler(); s.collection.objects.link(l)
bpy.ops.mesh.primitive_plane_add(size=4000, location=(0, 0, 0)); bpy.context.object.data.materials.append(paint('water', (.03, .075, .06), .12, 0, 0, .8))
bpy.ops.mesh.primitive_plane_add(size=4000, location=(0, 0, -95 / SCALE)); bpy.context.object.data.materials.append(paint('bed', (.2, .17, .1), .9))
bpy.ops.mesh.primitive_cylinder_add(radius=22 / SCALE, depth=180 / SCALE, location=(0, 0, 0)); figure = bpy.context.object; figure.data.materials.append(paint('figure', (.35, .12, .08), .8))
at, to, fov = CAMS[cam_name]; cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam')); s.collection.objects.link(cam); s.camera = cam; cam.location = local(*at); cam.data.angle = math.radians(fov); cam.data.clip_end = 5000; cam.rotation_euler = (local(*to) - cam.location).to_track_quat('-Z', 'Y').to_euler()

T = lambda v: Vector((v[0], v[2], v[1]))
def frame(f):
    """What a rig frame does to this scene's three axes, and where it puts the origin."""
    m = Matrix.Identity(4)
    for k, v in enumerate((T(f[0:3]), T(f[6:9]), T(f[3:6]), T(f[9:12]) * 100)): m.col[k][:3] = v
    return m
A = rig.matrix_world.copy(); rest = [frame(f).inverted() for f in poses['rest']]; out = Path(args[0]); out.mkdir(parents=True, exist_ok=True)
for name in args[1:] or [p for p in poses if p != 'rest']:
    for i, f in enumerate(poses[name]): rig.pose.bones['rb%02d' % i].matrix = A.inverted() @ (frame(f) @ rest[i]) @ A @ rig.data.bones['rb%02d' % i].matrix_local
    figure.hide_render = name not in VISIT
    if name in VISIT: x, z = VISIT[name]; figure.location = (x * 100, z * 100, (1.9 * 100) - 90 / SCALE)
    bpy.context.view_layer.update(); s.render.filepath = str(out / ('%s_%s.png' % (cam_name, name))); bpy.ops.render.render(write_still=True)
