"""Blender half of build.ts: turns the exported Seeker into fit.blend, measurements.json and preview.png.

Input is in the game's axes: metres, Y up, facing -Z, the character's right at +X. Blender gets Z up, facing +Y,
right still at +X, which is what its glTF exporter turns back into the game's axes.

Everything is built at modelling height, the armature's Rest Position. The saved pose then seats each joint where the
standing Seeker carries it, so the file opens with the game's own proportions.
"""
import base64
import json
import os
import sys

import bmesh
import bpy
import numpy as np
from mathutils import Matrix, Vector
from mathutils.bvhtree import BVHTree

DATA = sys.argv[sys.argv.index('--') + 1]
OUT = os.path.dirname(DATA)
with open(DATA, encoding='utf8') as f:
    src = json.load(f)

to_blender = lambda p: np.stack([p[..., 0], -p[..., 2], p[..., 1]], -1)
to_game = lambda p: np.stack([p[..., 0], p[..., 2], -p[..., 1]], -1)
vec = lambda p: Vector(to_blender(np.array(p, float)))
linear = lambda c: np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)
tidy = lambda p: [round(float(v), 4) + 0.0 for v in p]


def check(ok, message):
    if not ok:
        raise SystemExit(f'FIT CHECK FAILED: {message}')


bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.context.preferences.filepaths.save_version = 0
scene = bpy.context.scene
scene.unit_settings.system = 'METRIC'
groups = {}
for name in ('Body', 'Outfit', 'Examples', 'Rig', 'Mounts', 'Guides', 'Hulls'):
    groups[name] = bpy.data.collections.new(name)
    scene.collection.children.link(groups[name])

material = bpy.data.materials.new('Seeker colours')
nodes = material.node_tree.nodes
paint = nodes.new('ShaderNodeVertexColor')
paint.layer_name = 'Color'
shader = next(n for n in nodes if n.type == 'BSDF_PRINCIPLED')
shader.inputs['Roughness'].default_value = 0.8
material.node_tree.links.new(paint.outputs['Color'], shader.inputs['Base Color'])


def add_mesh(name, group, points, edges=(), faces=(), color=None):
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(points, edges, faces)
    if color is not None:
        rgba = np.ones((len(mesh.vertices), 4), np.float32)
        rgba[:, :3] = color
        mesh.color_attributes.new('Color', 'FLOAT_COLOR', 'POINT').data.foreach_set('color', rgba.ravel())
        mesh.materials.append(material)
    ob = bpy.data.objects.new(name, mesh)
    groups[group].objects.link(ob)
    return ob


# ------------------------------------------------------------------------------------------------ rig

# Every joint rests unrotated in the game, so every bone here keeps the scene's own axes: X right, Y front, Z up.
rig = bpy.data.objects.new('Seeker rig', bpy.data.armatures.new('Seeker rig'))
groups['Rig'].objects.link(rig)
rig.data.display_type = 'STICK'
rig.data.show_names = rig.show_in_front = True
rig.data.pose_position = 'REST'
bpy.context.view_layer.objects.active = rig
bpy.ops.object.mode_set(mode='EDIT')
for joint in src['joints']:
    bone = rig.data.edit_bones.new(joint['name'])
    bone.head = vec(joint['at'])
    bone.tail = bone.head + Vector((0, 0.03, 0))
# The game may list a joint before the one it hangs on.
for joint in src['joints']:
    if joint['parent']:
        rig.data.edit_bones[joint['name']].parent = rig.data.edit_bones[joint['parent']]
bpy.ops.object.mode_set(mode='OBJECT')
names = [joint['name'] for joint in src['joints']]
for joint in src['joints']:
    bone = rig.data.bones[joint['name']]
    check((bone.matrix_local - Matrix.Translation(vec(joint['at']))).to_translation().length < 1e-6 and
          bone.matrix_local.to_quaternion().angle < 1e-4, f'joint {bone.name} moved')


def ride(ob, bone, matrix=Matrix()):
    """Follow a joint while staying where `matrix` puts it in the bind pose."""
    ob.parent, ob.parent_type, ob.parent_bone = rig, 'BONE', bone
    bpy.context.view_layer.update()
    ob.matrix_world = matrix


# --------------------------------------------------------------------------------------------- meshes

read = lambda m, key, width, kind=np.float32: np.frombuffer(base64.b64decode(m[key]), kind).reshape(-1, width)
shift_of = lambda j: to_blender(np.array(j['worn'], float) - np.array(j['at'], float))
worn_at = {}  # name: points as the standing Seeker wears them
solid = {}  # name: (points in Blender axes, triangles, strongest joint of each point)
for m in src['meshes']:
    used, index = np.unique(read(m, 'index', 3, np.uint32), return_inverse=True)
    index = index.reshape(-1, 3)
    points = to_blender(read(m, 'position', 3)[used])
    if 'image' in m:
        image = bpy.data.images.load(m['image'])
        image.alpha_mode = 'CHANNEL_PACKED'
        w, h = image.size
        pixels = np.empty(w * h * 4, np.float32)
        image.pixels.foreach_get(pixels)
        uv = read(m, 'uv', 2)[used]
        # glTF counts rows from the top, Blender from the bottom.
        x, y = (np.clip((t * s).astype(int), 0, s - 1) for t, s in ((uv[:, 0], w), (1 - uv[:, 1], h)))
        color = linear(pixels.reshape(h, w, 4)[y, x, :3])
        bpy.data.images.remove(image)
        os.remove(m['image'])
    elif 'tint' in m:
        color = linear(np.array([m['tint'] >> s & 255 for s in (16, 8, 0)]) / 255)
    else:
        color = read(m, 'color', 4)[used, :3]
    ob = add_mesh(m['name'], m['group'], points, faces=index.tolist(), color=color)
    check(len(ob.data.polygons) == len(index), f'{ob.name} lost triangles')
    ob.data.normals_split_custom_set_from_vertices(to_blender(read(m, 'normal', 3)[used]).tolist())
    strongest = np.full(len(points), -1)
    if 'skinIndex' in m:
        joint, weight = read(m, 'skinIndex', 4)[used].astype(int), read(m, 'skinWeight', 4)[used]
        strongest = joint[np.arange(len(joint)), weight.argmax(1)]
        for j in np.unique(joint[weight > 0]):
            group = ob.vertex_groups.new(name=names[j])
            share = np.where(joint == j, weight, 0).sum(1)
            for i in np.nonzero(share)[0]:
                group.add([int(i)], float(share[i]), 'REPLACE')
        ob.parent = rig
        ob.modifiers.new('Rig', 'ARMATURE').object = rig
        # Joints are only shifted at rest, so a point goes the way its weights share out.
        seats = np.array([shift_of(j) for j in src['joints']])
        worn_at[ob.name] = points + np.einsum('nk,nkd->nd', weight, seats[joint])
    else:
        worn_at[ob.name] = points
    solid[ob.name] = (points, index, strongest)

# The seat of each joint, as a shift from its parent: today only the head has one. Bones share the scene's axes.
by_name = {joint['name']: joint for joint in src['joints']}
shift = {n: vec(j['worn']) - vec(j['at']) for n, j in by_name.items()}
for name, joint in by_name.items():
    rig.pose.bones[name].location = shift[name] - (shift[joint['parent']] if joint['parent'] else Vector())
moved = [name for name in names if shift[name].length > 1e-5]

# The rest pose must leave every point where it was modelled.
bpy.context.view_layer.update()
depsgraph = bpy.context.evaluated_depsgraph_get()


def evaluated(name):
    mesh = bpy.data.objects[name].evaluated_get(depsgraph).data
    posed = np.empty(len(mesh.vertices) * 3, np.float32)
    mesh.vertices.foreach_get('co', posed)
    return posed.reshape(-1, 3)


for name, (points, *_) in solid.items():
    check(np.abs(evaluated(name) - points).max() < 1e-5, f'{name} moves in the rest pose')

# A misplaced head would put the mounts in the wrong place too, so stop there first.
if src['sculpted']:
    face = to_game(solid['head'][0])
    nose, eye, skull = face[face[:, 2].argmin()], src['eye'], src['skull']['at']
    check(abs(face[:, 1].max() - skull[1] - src['skull']['r'][1]) < 0.06, 'the sculpted head is the wrong height for the skull')
    check(abs(nose[0]) < 0.02 and nose[2] < eye[2] and nose[1] < eye[1], f'the sculpted face does not look along -Z (nose at {tidy(nose)})')
    for side in (-1, 1):
        gap = np.linalg.norm(face - np.array([side * eye[0], eye[1], eye[2]]), axis=1).min()
        check(gap < 0.03, f'the sculpted eyelids are {gap:.3f} m from the eye joints')

# ------------------------------------------------------------------------------ mounts, hulls, guides


def tree(wanted):
    points, faces, n = [], [], 0
    for name in wanted:
        p, t, _ = solid[name]
        points.append(p)
        faces.append(t + n)
        n += len(p)
    return BVHTree.FromPolygons(np.concatenate(points).tolist(), np.concatenate(faces).tolist())


report = dict(
    head=src['head'], units='metres', axes='game: X right, Y up, -Z front',
    heights='joints, mounts and hulls are where parts are modelled (Rest Position); worn_shift is how far each joint is carried from there in the game',
    worn_shift={n: tidy(to_game(np.array(shift[n]))) for n in moved},
    joints={j['name']: tidy(j['at']) for j in src['joints']}, mounts={}, hulls={})
frames = []
for m in src['mounts']:
    out = vec(m['out']).normalized()
    up = vec(m['up'])
    up = (up - out * up.dot(out)).normalized()
    at = vec(m['at'])
    if 'over' in m:
        hit = tree(m['over']).ray_cast(at + out, -out, 1)[0]
        check(hit is not None, f'nothing to seat {m["name"]} on')
        at = hit
    frame = Matrix((out.cross(up), out, up)).transposed().to_4x4()
    frame.translation = at
    ob = bpy.data.objects.new('mount ' + m['name'], None)
    groups['Mounts'].objects.link(ob)
    ob.empty_display_type, ob.empty_display_size = 'ARROWS', 0.06
    ob.show_name = ob.show_in_front = True
    ride(ob, m['bone'], frame)
    ob['joint'] = m['bone']
    frames.append((ob, frame))
    report['mounts'][m['name']] = dict(joint=m['bone'], at=tidy(to_game(np.array(at))), out=tidy(to_game(np.array(out))), up=tidy(to_game(np.array(up))))
bpy.context.view_layer.update()
for ob, frame in frames:
    check(max(abs(a - b) for r, s in zip(ob.matrix_world, frame) for a, b in zip(r, s)) < 1e-5, f'{ob.name} is out of place')

for h in src['hulls']:
    wanted = [names.index(b) for b in h['bones']]
    cloud = np.concatenate([p[np.isin(s, wanted)] for p, _, s in (solid[n] for n in src['skin'])])
    check(len(cloud) > 3, f'nothing inside hull {h["name"]}')
    bm = bmesh.new()
    for p in cloud:
        bm.verts.new(p)
    made = bmesh.ops.convex_hull(bm, input=bm.verts)
    bmesh.ops.delete(bm, geom=list({v for v in made['geom_interior'] + made['geom_unused'] if isinstance(v, bmesh.types.BMVert)}), context='VERTS')
    ob = add_mesh('hull ' + h['name'], 'Hulls', [])
    bm.to_mesh(ob.data)
    bm.free()
    ob.display_type = 'WIRE'
    ride(ob, h['bones'][0])
    game = to_game(cloud)
    report['hulls'][h['name']] = dict(min=tidy(game.min(0)), max=tidy(game.max(0)))

for g in src['guides']:
    loops = to_blender(np.array(g['rings'], float))
    count, size = loops.shape[:2]
    edges = [(r * size + i, r * size + (i + 1) % size) for r in range(count) for i in range(size)]
    edges += [(r * size + i, (r + 1) * size + i) for r in range(count - 1) for i in range(0, size, size // 8)]
    ob = add_mesh('guide ' + g['name'], 'Guides', loops.reshape(-1, 3).tolist(), edges)
    ob.show_in_front = True
    ride(ob, g['bone'])
arrow = bpy.data.objects.new('FRONT (game -Z)', None)
groups['Guides'].objects.link(arrow)
arrow.empty_display_type, arrow.empty_display_size, arrow.show_name = 'SINGLE_ARROW', 0.5, True
arrow.rotation_euler.x = -np.pi / 2

# --------------------------------------------------------------------------------------- sanity checks

# From here on the Seeker stands as in the game. Everything hung on a joint must have come along with it.
rig.data.pose_position = 'POSE'
bpy.context.view_layer.update()
depsgraph = bpy.context.evaluated_depsgraph_get()
for joint in src['joints']:
    check((rig.pose.bones[joint['name']].head - vec(joint['worn'])).length < 1e-5, f'joint {joint["name"]} is not where the game carries it')
for name, points in worn_at.items():
    check(np.abs(evaluated(name) - points).max() < 1e-5, f'{name} is not worn where the game wears it')
for ob, frame in frames:
    check((ob.matrix_world.translation - frame.translation - shift[ob['joint']]).length < 1e-5, f'{ob.name} did not follow {ob["joint"]}')
if src['sculpted']:
    for side, name in ((-1, 'eyeL'), (1, 'eyeR')):
        ball = evaluated('eyes')
        off = ball[ball[:, 0] * side > 0] - np.array(rig.pose.bones[name].head)
        # Only the front of each eye is modelled: centred on its joint across and up, and one radius from it all over.
        middle = (off.min(0) + off.max(0)) / 2
        reach = np.linalg.norm(off, axis=1)
        check(np.hypot(middle[0], middle[2]) < 0.001 and np.ptp(reach) < 0.002, f'{name} is out of its socket')

figure = to_game(np.concatenate([worn_at[m['name']] for m in src['meshes'] if m['group'] != 'Examples']))
low, high = figure.min(0), figure.max(0)
report['clothed'] = dict(min=tidy(low), max=tidy(high))
check(abs(low[1]) < 0.03 and 1.6 < high[1] < 2.1, f'the figure stands from {low[1]:.3f} to {high[1]:.3f} m')
joint = report['joints']
check(joint['toeR'][2] < joint['footR'][2] and joint['handR'][0] > 0 > joint['handL'][0], 'the figure faces the wrong way')
scene['head'] = src['head']
scene['worn_shift'] = json.dumps(report['worn_shift'])
# Opens on the dressed Seeker in colour. The eye beside each collection brings the working layers back.
for name in ('Examples', 'Rig', 'Mounts', 'Guides', 'Hulls'):
    bpy.context.view_layer.layer_collection.children[name].hide_viewport = True
for screen in bpy.data.screens:
    for area in screen.areas:
        if area.type == 'VIEW_3D':
            area.spaces.active.shading.color_type = 'VERTEX'
bpy.ops.wm.save_as_mainfile(filepath=os.path.join(OUT, 'fit.blend'), compress=True)
with open(os.path.join(OUT, 'measurements.json'), 'w', encoding='utf8') as f:
    json.dump(report, f, indent=1)

# -------------------------------------------------------------------------- preview, never saved above

groups['Examples'].hide_render = groups['Hulls'].hide_render = True
sticks = []


def stick(a, b, color, r=0.0022):
    side = (b - a).orthogonal().normalized() * r
    other = side.cross((b - a).normalized())
    ring = (side, other, -side, -other)
    faces = [(i, (i + 1) % 4, 4 + (i + 1) % 4, 4 + i) for i in range(4)] + [(3, 2, 1, 0), (4, 5, 6, 7)]
    sticks.append(add_mesh('stick', 'Mounts', [p + s for p in (a, b) for s in ring], faces=faces, color=color))


for ob, _ in frames:
    frame = ob.matrix_world
    at = frame.translation
    for axis, color in enumerate(((0.9, 0.03, 0.03), (0.03, 0.7, 0.03), (0.05, 0.15, 1))):
        stick(at, at + frame.col[axis].to_3d() * 0.07, color)
for j in src['joints']:
    # Some weapon joints share a point until they slide apart.
    if j['parent'] and (rig.pose.bones[j['parent']].head - rig.pose.bones[j['name']].head).length > 1e-4:
        stick(rig.pose.bones[j['parent']].head.copy(), rig.pose.bones[j['name']].head.copy(), (1, 0.6, 0.02), 0.0014)
for g in src['guides']:
    for loop in g['rings']:
        for a, b in zip(loop, loop[1:] + loop[:1]):
            stick(vec(a) + shift[g['bone']], vec(b) + shift[g['bone']], (0.02, 0.6, 0.7), 0.0007)

camera = bpy.data.objects.new('Camera', bpy.data.cameras.new('Camera'))
scene.collection.objects.link(camera)
scene.camera = camera
camera.data.type, camera.data.ortho_scale = 'ORTHO', 2.1
scene.render.engine = 'BLENDER_WORKBENCH'
scene.render.resolution_x, scene.render.resolution_y = 600, 1000
scene.view_settings.view_transform = 'Standard'
scene.display.shading.color_type = 'VERTEX'
scene.display.shading.show_cavity = True
shot = scene.render.filepath = os.path.join(OUT, 'shot.png')
scene.render.film_transparent = True


def shoot():
    """Colour over nothing, and coverage."""
    bpy.ops.render.render(write_still=True)
    image = bpy.data.images.load(shot)
    pixels = np.array(image.pixels, np.float32).reshape(1000, 600, 4)
    bpy.data.images.remove(image)
    return pixels[..., :3], pixels[..., 3:]


plain, marked = [], []
for away in ((0, 1), (1, 0), (0, -1), (-1, 0)):  # front, right, back, left
    direction = Vector((*away, 0))
    camera.location = direction * 5 + Vector((0, 0, 0.97))
    camera.rotation_euler = direction.to_track_quat('Z', 'Y').to_euler()
    groups['Mounts'].hide_render, groups['Body'].hide_render, groups['Outfit'].hide_render = True, False, False
    color, cover = shoot()
    plain.append(color * cover + 0.62 * (1 - cover))
    groups['Mounts'].hide_render, groups['Body'].hide_render, groups['Outfit'].hide_render = False, True, True
    color, cover = shoot()
    marked.append(color * cover + (plain[-1] * 0.35 + 0.55) * (1 - cover))
sheet_pixels = np.ones((2000, 2400, 4), np.float32)
sheet_pixels[..., :3] = np.concatenate([np.concatenate(row, 1) for row in (marked, plain)])
os.remove(shot)
sheet = bpy.data.images.new('preview', 2400, 2000)
sheet.pixels.foreach_set(sheet_pixels.ravel())
sheet.filepath_raw, sheet.file_format = os.path.join(OUT, 'preview.png'), 'PNG'
sheet.save()
print(f'FIT READY  head: {src["head"]}  height: {high[1] - low[1]:.3f} m  joints: {len(names)}  mounts: {len(frames)}  {OUT}')
