"""Contact-sheet renders for checking the art. blender -b <file.blend> --python scripts/seeker_look.py -- <out name> <shot> ...

A shot is name:x,y,z:distance:azimuth:elevation[:lens]. Azimuth 0 looks at the face, 180 at the back, 90 at the character's left.
"""
import sys; from pathlib import Path; sys.path.insert(0, str(Path(__file__).parent))
from seeker_common import *
from math import radians, sin, cos
def light(sun=3.2, sky=0.55):
    s = bpy.context.scene; w = bpy.data.worlds.new('W'); s.world = w; w.use_nodes = True; w.node_tree.nodes['Background'].inputs[0].default_value = (0.62, 0.72, 0.85, 1); w.node_tree.nodes['Background'].inputs[1].default_value = sky
    for rot, e, c in (((48, 0, 35), sun, (1, .9, .74)), ((60, 0, 215), sun * .45, (.7, .82, 1))):
        d = bpy.data.lights.new('L', 'SUN'); d.energy = e; d.color = c; d.angle = 0.05; o = bpy.data.objects.new('L', d); o.rotation_euler = [radians(a) for a in rot]; s.collection.objects.link(o)
def shoot(out, shots, size=(700, 900), samples=24):
    s = bpy.context.scene; s.render.engine = 'CYCLES'; p = bpy.context.preferences.addons['cycles'].preferences; p.compute_device_type = 'HIP'; p.get_devices()
    for d in p.devices: d.use = d.type == 'HIP'
    s.cycles.device = 'GPU'; s.cycles.samples = samples; s.cycles.use_denoising = True; s.view_settings.view_transform = 'AgX'; s.render.resolution_x, s.render.resolution_y = size
    cam = bpy.data.cameras.new('C'); co = bpy.data.objects.new('C', cam); s.collection.objects.link(co); s.camera = co; cam.clip_end = 5000; files = []
    for shot in shots:
        n, c, dist, az, el, *lens = shot.split(':'); c = Vector([float(v) for v in c.split(',')]); az, el = radians(float(az)), radians(float(el)); cam.lens = float(lens[0]) if lens else 60
        co.location = c + Vector((sin(az) * cos(el), -cos(az) * cos(el), sin(el))) * float(dist); co.rotation_euler = (c - co.location).to_track_quat('-Z', 'Y').to_euler()
        s.render.filepath = str(WORK / f'_{out}_{n}.png'); bpy.ops.render.render(write_still=True); files.append(s.render.filepath)
    ims = []
    for f in files: i = bpy.data.images.load(f); i.colorspace_settings.name = 'Non-Color'; ims.append(np.array(i.pixels[:], np.float32).reshape(size[1], size[0], 4)); Path(f).unlink()
    cols = min(4, len(ims)); rows = -(-len(ims) // cols); sheet = np.ones((rows * size[1], cols * size[0], 4), np.float32)
    for k, im in enumerate(ims): r = rows - 1 - k // cols; sheet[r * size[1]:(r + 1) * size[1], (k % cols) * size[0]:(k % cols + 1) * size[0]] = im
    o = bpy.data.images.new('sheet', sheet.shape[1], sheet.shape[0]); o.colorspace_settings.name = 'Non-Color'; o.pixels = sheet.ravel(); o.filepath_raw = str(QA / f'{out}.png'); o.file_format = 'PNG'; o.save(); print('SHEET', o.filepath_raw)
if __name__ == '__main__':
    a = args(); light(); QA.mkdir(exist_ok=True); shoot(a[0], a[1:])
