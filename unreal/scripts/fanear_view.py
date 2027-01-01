"""Offline look at the Fanear in the poses fanear_check.py --poses writes. Nothing here ships.

blender -b --factory-startup --python scripts/fanear_view.py -- <out_dir> <camera>:<pose>[:lod1|lod2|box] ...

Poses the real FBX bone by bone with the same arithmetic as FanearVisualComponent.cpp, in plain colours on open ground in
late sun, with a hunter-sized figure beside it. Cameras: quarter front side back far close hub hunter top.
"""
import json, math, sys
from pathlib import Path
import bpy, numpy as np
from mathutils import Matrix, Vector
ART = Path(__file__).resolve().parents[1] / 'assets/fanear'; args = sys.argv[sys.argv.index('--') + 1:]; out = Path(args[0]).resolve(); out.mkdir(parents=True, exist_ok=True)
POSES = json.loads((ART / 'qa/poses.json').read_text()); INFO = json.loads((ART / 'export/fanear.json').read_text()); REST = INFO['rest']; FAN, PER = 24, 21
# Where the camera stands and looks, in centimetres: forward, right, up. Then its angle of view.
CAMS = {'quarter': ((430, 300, 165), (0, 0, 66), 38), 'left': ((380, -360, 150), (0, 0, 66), 38), 'front': ((560, 20, 125), (0, 0, 72), 36), 'side': ((0, 560, 110), (0, 0, 70), 36), 'back': ((-440, 260, 200), (0, 0, 66), 38), 'far': ((2400, 1500, 240), (0, 0, 75), 12), 'close': ((215, 130, 120), (35, 5, 62), 42), 'hub': ((120, 215, 130), (0, 62, 84), 36), 'rear': ((-215, -150, 150), (-30, 0, 66), 42), 'hunter': ((780, 60, 175), (0, 0, 60), 50), 'top': ((60, 10, 620), (0, 0, 0), 38)}
bpy.ops.wm.read_factory_settings(use_empty=True); s = bpy.context.scene; s.unit_settings.system = 'METRIC'; s.unit_settings.scale_length = 0.01
def paint(name, color, rough=.6, metal=0, glow=0, thin=0):
    m = bpy.data.materials.new(name); b = next(n for n in m.node_tree.nodes if n.type == 'BSDF_PRINCIPLED'); I = b.inputs; I['Base Color'].default_value = (*color, 1); I['Roughness'].default_value = rough; I['Metallic'].default_value = metal; I['Emission Color'].default_value = (*color, 1); I['Emission Strength'].default_value = glow
    if thin: # sunlight through the membrane
        t = m.node_tree.nodes.new('ShaderNodeBsdfTranslucent'); t.inputs['Color'].default_value = (*[min(1, c * 1.5) for c in color], 1); mix = m.node_tree.nodes.new('ShaderNodeMixShader'); mix.inputs[0].default_value = .45; o = next(n for n in m.node_tree.nodes if n.type == 'OUTPUT_MATERIAL'); m.node_tree.links.new(b.outputs[0], mix.inputs[1]); m.node_tree.links.new(t.outputs[0], mix.inputs[2]); m.node_tree.links.new(mix.outputs[0], o.inputs[0])
    return m
COATS = [paint(x['name'], x['color'], x['rough'], x['metal'], x['glow'] * 1.5, x['name'] in INFO['membranes']) for x in INFO['surfaces']]
MODELS = {}
def model(l):
    if l not in MODELS:
        before = set(bpy.data.objects); bpy.ops.import_scene.fbx(filepath=str(ART / ('import/SKM_Fanear%s.fbx' % ('_LOD%d' % l if l else ''))), use_custom_normals=True); new = set(bpy.data.objects) - before
        ob = next(o for o in new if o.type == 'MESH'); rig = next(o for o in new if o.type == 'ARMATURE'); me = ob.data; me.materials.clear()
        for m in COATS: me.materials.append(m)
        uv = np.empty(len(me.loops) * 2, np.float32); me.uv_layers[1].data.foreach_get('uv', uv); me.polygons.foreach_set('material_index', np.round(1 - uv.reshape(-1, 2)[::3, 1]).astype(np.int32)); me.update(); MODELS[l] = (ob, rig)
    return MODELS[l]
s.render.engine = 'BLENDER_EEVEE'; s.render.resolution_x, s.render.resolution_y = 1000, 720; s.view_settings.view_transform = 'AgX'; s.view_settings.look = 'AgX - Medium High Contrast'
try: s.eevee.taa_render_samples = 24; s.eevee.use_raytracing = True
except Exception: pass
w = bpy.data.worlds.new('sky'); s.world = w; b = next(n for n in w.node_tree.nodes if n.type == 'BACKGROUND'); b.inputs['Color'].default_value, b.inputs['Strength'].default_value = (.46, .58, .74, 1), .75
l = bpy.data.objects.new('sun', bpy.data.lights.new('sun', 'SUN')); l.data.energy, l.data.color, l.data.angle = 4.4, (1, .84, .62), .01; l.rotation_euler = Vector((-.55, .62, -.55)).to_track_quat('-Z', 'Y').to_euler(); s.collection.objects.link(l)
bpy.ops.mesh.primitive_plane_add(size=9000); g = bpy.context.object; g.data.materials.append(paint('ground', (.135, .15, .055), .95))
bpy.ops.mesh.primitive_cylinder_add(radius=20, depth=150, location=(-40, 210, 75)); man = bpy.context.object; man.data.materials.append(paint('man', (.25, .1, .07), .8)); bpy.ops.mesh.primitive_uv_sphere_add(radius=13, location=(-40, 210, 168)); head = bpy.context.object; head.data.materials.append(man.data.materials[0])
BOX = paint('box', (.1, .9, 1), .5, 0, 1); boxes = []
cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam')); s.collection.objects.link(cam); s.camera = cam; cam.data.clip_end = 20000
def frame(f):
    """Unreal's frame in this scene, whose y runs the other way: both sides of it are mirrored."""
    m = Matrix.Identity(4)
    for k in range(3): m.col[k][:3] = (f[k * 3], -f[k * 3 + 1], f[k * 3 + 2])
    m.col[1] = -m.col[1]; m.col[3][:3] = (f[9], -f[10], f[11]); return m
for job in args[1:]:
    cn, pn, *more = job.split(':'); level = next((int(x[3]) for x in more if x.startswith('lod')), 0); ob, rig = model(level); P = POSES[pn]; A = rig.matrix_world.copy()
    for k, (o, r) in MODELS.items(): o.hide_render = k != level
    for i, f in enumerate(P['bones']):
        M = frame(f) @ frame(REST[i]).inverted(); part = (i - FAN) % PER if i >= FAN else -1; side = (i - FAN) // PER if i >= FAN else 0
        if (part == 2 and not P['stub'][side]) or (part >= 5 and not P['fan'][side]): M = frame(f) @ Matrix.Scale(.0001, 4) @ frame(REST[i]).inverted()
        rig.pose.bones['fb%02d' % i].matrix = A.inverted() @ M @ A @ rig.data.bones['fb%02d' % i].matrix_local
    for m, x in zip(COATS, INFO['surfaces']):
        b = next(n for n in m.node_tree.nodes if n.type == 'BSDF_PRINCIPLED').inputs
        if x['name'] in INFO['membranes']: b['Emission Strength'].default_value = P['charge'] * 2.5
        if x['name'] == 'LIGHT': c = [p + (q - p) * P['warning'] for p, q in zip((.04, .76, .62), (1, .42, .05))]; b['Emission Color'].default_value = (*c, 1); b['Base Color'].default_value = (*[v * (.1 + .9 * min(1, P['eye'])) for v in c], 1); b['Emission Strength'].default_value = 2 * P['eye']
    for o in boxes: bpy.data.objects.remove(o)
    boxes.clear()
    if 'box' in more:
        for k in range(2):
            f, h = P['boxes'][k * 2], P['boxes'][k * 2 + 1]; bpy.ops.mesh.primitive_cube_add(size=2); o = bpy.context.object; o.matrix_world = frame(f) @ Matrix.Diagonal((*h, 1)); o.modifiers.new('w', 'WIREFRAME').thickness = .02; o.data.materials.append(BOX); boxes.append(o)
    man.hide_render = head.hide_render = cn in ('close', 'hub', 'top', 'rear')
    at, to, fov = CAMS[cn]; V = lambda p: Vector((p[0], -p[1], p[2])); cam.location = V(at); cam.data.angle = math.radians(fov); cam.rotation_euler = (V(to) - V(at)).to_track_quat('-Z', 'Y').to_euler()
    bpy.context.view_layer.update(); s.render.filepath = str(out / (job.replace(':', '_') + '.png')); bpy.ops.render.render(write_still=True)
