"""Apply or check the artist's distance thresholds on existing meadow LODs."""
from pathlib import Path
import array
import math
import os
import struct
import unreal

SWITCH = {'Oak': (28, 70), 'Pine': (28, 70), 'Bush': (11, 30), 'Ivy': (22,), 'Grass': (8, 20), 'Fern': (9, 22), 'Clover': (8,)}  # metres at which each coarser version takes over

def thresholds(name, radius, count):
    distances = next((v for k, v in SWITCH.items() if k in name), (9, 22))
    sizes = [1.0] + [min(.95, 1.78 * radius * .62 / (m * 100)) for m in distances[:count - 1]]
    if len(sizes) != count or any(b >= a for a, b in zip(sizes, sizes[1:])):
        raise ValueError(f"Unexpected LODs for {name}: {sizes} vs {count}")
    return sizes


def set_sizes(mesh, name, radius, count, check_only=False):
    # Python commandlets may have no instantiated editor subsystem. This
    # stateless UE interface reads and changes the supplied mesh only.
    api = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    if api is None:
        api = unreal.get_default_object(unreal.StaticMeshEditorSubsystem)
    sizes = thresholds(name, radius, count)
    if not check_only and not api.set_lod_screen_sizes(mesh, sizes):
        raise RuntimeError(f"Could not set the switch distances on {name}")
    actual = list(api.get_lod_screen_sizes(mesh))
    if len(sizes) != len(actual) or any(abs(x-y) > 1.e-4 for x,y in zip(sizes, actual)):
        raise RuntimeError(f"{name}: expected {sizes}, got {actual}")


def source_radius(file):
    data = file.read_bytes()
    magic, sections = struct.unpack_from('<4sI', data)
    if magic != b'RCH1':
        raise ValueError(file)
    offset, r2 = 8, 0.
    for i in range(sections):
        _, nv, nt = struct.unpack_from('<16sII', data, offset)
        offset += 24
        xyz = array.array('f')
        xyz.frombytes(data[offset:offset + 12 * nv])
        r2 = max(r2, max(x*x + y*y + z*z for x,y,z in zip(*[iter(xyz)]*3)))
        offset += nv * 48 + nt * 12
    if offset != len(data):
        raise ValueError(file)
    return math.sqrt(r2)


def update():
    folder = Path(__file__).resolve().parents[1] / 'assets/reach/mesh'
    check_only = os.environ.get('CALYX_CHECK_LODS') == '1'
    updated = 0
    for f in sorted(folder.glob('*.lod1.reach')):
        name = f.name.split('.')[0]
        asset = unreal.load_asset('/Game/Hunt/Reach/Meshes/' + name)
        if not asset:
            raise RuntimeError(f"Required mesh missing: {name}")
        count = len(list(folder.glob(name + '.lod*.reach')))
        set_sizes(asset, name, source_radius(folder / (name + '.lod0.reach')), count, check_only)
        if not check_only and not unreal.EditorAssetLibrary.save_loaded_asset(asset, False):
            raise RuntimeError(f"Could not save {name}")
        updated += 1
    if updated == 0:
        raise RuntimeError("No multi-LOD assets found")
    unreal.log(f"REACH LODS {'VERIFIED' if check_only else 'UPDATED'}: {updated} meshes")


if __name__ == '__main__':
    update()
