"""Renders the exported GLB on grey stand-ins for the waystation masonry. Nothing here ships."""
import math
import os
import sys

import bpy
from mathutils import Vector

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))
args = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
GLB = os.path.join(ROOT, 'apps', 'client', 'public', 'models', 'waystation.glb')
OUT = os.path.join(ROOT, '.artifacts', 'waystation')

# name: camera, target (game axes, floor at 0), vertical field of view
VIEWS = {
    'approach': ((-7.4, 0.9, 5.0), (0.2, 2.1, -0.2), 52),
    'far': ((-14.5, 0.9, 8.5), (0, 2.4, 0), 40),
    'stair': ((-3.3, 1.75, 0.5), (1.6, 1.6, -0.35), 62),
    'bench': ((-0.5, 1.65, 0.5), (1.6, 1.05, -0.4), 52),
    'loom': ((0.35, 1.7, -0.55), (1.8, 1.55, -0.45), 58),
    'above': ((-6.0, 8.2, 5.4), (0.2, 3.4, 0), 44),
    'north': ((-5.2, 1.4, -6.6), (0.4, 2.7, -0.4), 50),
    'back': ((7.4, 3.0, 4.4), (0.6, 2.9, 0), 48),
    'crown': ((-0.6, 4.9, 1.6), (1.7, 4.95, -1.2), 50),
    'under': ((-1.0, 1.7, 1.2), (0.6, 4.4, -0.7), 70),
    'pillar': ((-4.3, 1.9, 1.2), (-2.0, 2.3, -1.5), 48),
}

for ob in list(bpy.data.objects):
    bpy.data.objects.remove(ob)
bpy.ops.import_scene.gltf(filepath=GLB)
imported = [o for o in bpy.data.objects if o.type == 'MESH']
print('IMPORTED', [(o.name, len(o.data.vertices), [m.name for m in o.data.materials]) for o in imported])

stone = bpy.data.materials.new('stand-in')
shader = next(n for n in stone.node_tree.nodes if n.type == 'BSDF_PRINCIPLED')
shader.inputs['Base Color'].default_value = (0.36, 0.32, 0.25, 1)
shader.inputs['Roughness'].default_value = 0.95
soil = stone.copy()
next(n for n in soil.node_tree.nodes if n.type == 'BSDF_PRINCIPLED').inputs['Base Color'].default_value = (0.10, 0.115, 0.05, 1)


def block(x, y, z, hx, hy, hz, yaw=0.0, mat=stone):
    bpy.ops.mesh.primitive_cube_add(size=2, location=(x, -z, y), rotation=(0, 0, yaw))
    ob = bpy.context.object
    ob.scale = (hx, hz, hy)
    ob.data.materials.append(mat)


block(0, -1.5, 0, 2.5, 1.5, 2.2)
for i in range(4):
    block(-2.72 - i * 0.44, -0.3 * (i + 0.5) - 1, 0.5, 0.22, 1, 1.15)
block(2.2, 1.25, -0.35, 0.3, 1.25, 1.85)
block(1.0, 0.775, -1.9, 0.9, 0.775, 0.3)
block(-0.55, 0.375, -1.9, 0.65, 0.375, 0.3)
block(0.7, 0.31, 1.55, 0.62, 0.31, 0.42, 0.3)
block(0, -2.5, 0, 60, 1, 60, 0, soil)
for x, z, h in ((-2.0, -1.72, 2.7), (-2.0, 1.75, 1.05)):
    bpy.ops.mesh.primitive_cylinder_add(radius=0.35, depth=h - 0.1, location=(x, -z, h / 2 - 0.05), vertices=26)
    bpy.context.object.data.materials.append(stone)

# The game's late sun, turned into the workshop's frame.
yaw = 0.2
sx, sy, sz = -0.507, 0.423, -0.751
direction = Vector((math.cos(yaw) * sx - math.sin(yaw) * sz, -(math.sin(yaw) * sx + math.cos(yaw) * sz), sy))
sun = bpy.data.objects.new('sun', bpy.data.lights.new('sun', 'SUN'))
sun.data.energy, sun.data.color, sun.data.angle = 5.0, (1, 0.80, 0.56), 0.01
sun.rotation_euler = direction.to_track_quat('Z', 'Y').to_euler()
bpy.context.scene.collection.objects.link(sun)
world = bpy.data.worlds.new('sky')
bpy.context.scene.world = world
back = next(n for n in world.node_tree.nodes if n.type == 'BACKGROUND')
back.inputs['Color'].default_value, back.inputs['Strength'].default_value = (0.50, 0.62, 0.78, 1), 0.75

scene = bpy.context.scene
scene.render.engine = 'BLENDER_EEVEE'
scene.render.resolution_x, scene.render.resolution_y = 1600, 900
scene.view_settings.view_transform = 'AgX'
camera = bpy.data.objects.new('camera', bpy.data.cameras.new('camera'))
scene.collection.objects.link(camera)
scene.camera = camera
camera.data.sensor_fit = 'VERTICAL'
for name in (args or VIEWS):
    eye, target, fov = VIEWS[name]
    eye, target = (Vector((p[0], -p[2], p[1])) for p in (eye, target))
    camera.location, camera.rotation_euler = eye, (target - eye).to_track_quat('-Z', 'Y').to_euler()
    camera.data.angle = math.radians(fov)
    scene.render.filepath = os.path.join(OUT, name + '.png')
    bpy.ops.render.render(write_still=True)
