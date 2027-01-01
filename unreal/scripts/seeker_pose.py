"""Quick pose check with the plain viewport renderer. blender -b <fitted.blend> --python scripts/seeker_pose.py -- <out name> [mantle]"""
import sys; from pathlib import Path; sys.path.insert(0, str(Path(__file__).parent))
from seeker_common import *
from math import radians, sin, cos
def turn(rig, n, axis, deg):
    b = rig.pose.bones[n]; h = b.head.copy(); b.matrix = Matrix.Translation(h) @ Matrix.Rotation(radians(deg), 4, axis) @ Matrix.Translation(-h) @ b.matrix; bpy.context.view_layer.update()
POSES = dict(rest=[], aim=[('spine_03', (0, 0, 1), 25), ('clavicle_l', (0, 0, 1), -6), ('upperarm_l', (1, 0, 0), -62), ('upperarm_l', (0, 0, 1), -25), ('lowerarm_l', (1, 0, 0), -25), ('upperarm_r', (1, 0, 0), -50), ('upperarm_r', (0, 1, 0), 40), ('lowerarm_r', (1, 0, 0), -80), ('thigh_l', (1, 0, 0), -35), ('calf_l', (1, 0, 0), 30), ('thigh_r', (1, 0, 0), 25), ('calf_r', (1, 0, 0), 25), ('head', (0, 0, 1), -25)],
    run=[('pelvis', (1, 0, 0), 10), ('thigh_l', (1, 0, 0), -70), ('calf_l', (1, 0, 0), 85), ('thigh_r', (1, 0, 0), 28), ('calf_r', (1, 0, 0), 55), ('upperarm_l', (1, 0, 0), 40), ('lowerarm_l', (1, 0, 0), -60), ('upperarm_r', (1, 0, 0), -40), ('lowerarm_r', (1, 0, 0), -50)])
def shots(out, rig, views, size=(520, 720)):
    s = bpy.context.scene; s.render.engine = 'BLENDER_WORKBENCH'; d = s.display.shading; d.light = 'STUDIO'; d.color_type = 'TEXTURE'; d.show_cavity = True; s.display.render_aa = '8'; s.render.resolution_x, s.render.resolution_y = size
    cam = bpy.data.cameras.new('C'); co = bpy.data.objects.new('C', cam); s.collection.objects.link(co); s.camera = co; cam.lens = 60; cam.clip_end = 3000; rows = []
    for pose, c, dist, az, el in views:
        for b in rig.pose.bones: b.matrix_basis = Matrix()
        bpy.context.view_layer.update()
        for n, ax, deg in POSES[pose]: turn(rig, n, ax, deg)
        c = Vector(c); az, el = radians(az), radians(el); co.location = c + Vector((sin(az) * cos(el), -cos(az) * cos(el), sin(el))) * dist; co.rotation_euler = (c - co.location).to_track_quat('-Z', 'Y').to_euler(); s.render.filepath = str(WORK / '_p.png'); bpy.ops.render.render(write_still=True)
        i = bpy.data.images.load(s.render.filepath); i.colorspace_settings.name = 'Non-Color'; rows.append(np.array(i.pixels[:], np.float32).reshape(size[1], size[0], 4)); bpy.data.images.remove(i)
    n = len(rows); k = 4; rows += [np.zeros_like(rows[0])] * (-n % k); S = np.vstack([np.hstack(rows[r:r + k]) for r in range(0, len(rows), k)][::-1]); i = bpy.data.images.new('s', S.shape[1], S.shape[0]); i.colorspace_settings.name = 'Non-Color'; i.pixels = S.ravel(); i.filepath_raw = str(QA / f'{out}.png'); i.file_format = 'PNG'; i.save()
def paint(o, files):
    for m, f in zip(o.data.materials, files):
        m.use_nodes = True; n = m.node_tree.nodes.new('ShaderNodeTexImage'); n.image = bpy.data.images.load(str(f)); m.node_tree.nodes.active = n
if __name__ == '__main__':
    a = args(); rig = bpy.data.objects['Armature']; o = bpy.data.objects['SKM_Seeker']; f = OUT / 'T_Seeker_BaseColor.png'; f = f if f.exists() else WORK / 'bake_color.png'; paint(o, [f, f])
    if 'mantle' in a:
        with bpy.data.libraries.load(str(WORK / 'mantle.blend')) as (src, dst): dst.objects = ['SKM_SeekerMantle']
        m = dst.objects[0]; bpy.context.scene.collection.objects.link(m); m.modifiers.clear(); bind(m, rig); paint(m, [OUT / 'T_Mantle_BaseColor.png'])
    shots(a[0], rig, [('rest', (0, 0, 92), 430, 0, 0), ('rest', (0, 0, 92), 430, 180, 5), ('aim', (0, 0, 92), 430, 30, 5), ('aim', (0, 0, 92), 430, 200, 10), ('run', (0, 0, 92), 430, 75, 5), ('run', (0, 0, 92), 430, 150, 10), ('aim', (0, 0, 140), 190, -20, 10), ('aim', (0, 0, 140), 190, 170, 20)])
