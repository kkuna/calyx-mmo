"""Every plant's own lighter versions, and the distances at which they take over. Applies both to the meshes that are there:

    python scripts/local_runtime.py reach_lods.py

With CALYX_CHECK_LODS=1 it only checks. reach_import.py, reach_trees_import.py and meadow_import.py use set_sizes() too.
"""
from pathlib import Path
import array
import math
import os
import runpy
import struct
import unreal

SWITCH = {'Oak': (28, 70, 140), 'Pine': (28, 70, 140), 'Bush': (11, 30), 'Ivy': (22,), 'Grass': (8, 20), 'Fern': (9, 22), 'Clover': (8,)}  # metres at which each coarser version takes over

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
    for i in range(count if not check_only else 0):
        # Unreal marks every level after the first for its own reduction, to 1/2, 1/4 and so on of the first, which would replace ours.
        own = api.get_lod_reduction_settings(mesh, i)
        for k, v in dict(percent_triangles=1., percent_vertices=1., max_deviation=0.).items():
            own.set_editor_property(k, v)
        api.set_lod_reduction_settings(mesh, i, own)
    if not check_only and not api.set_lod_screen_sizes(mesh, sizes):
        raise RuntimeError(f"Could not set the switch distances on {name}")
    actual = list(api.get_lod_screen_sizes(mesh))
    if len(sizes) != len(actual) or any(abs(x-y) > 1.e-4 for x,y in zip(sizes, actual)):
        raise RuntimeError(f"{name}: expected {sizes}, got {actual}")


def source_triangles(file):
    data = file.read_bytes()
    offset, total = 8, 0
    for i in range(struct.unpack_from('<4sI', data)[1]):
        _, nv, nt = struct.unpack_from('<16sII', data, offset)
        offset += 24 + nv * 48 + nt * 12
        total += nt
    return total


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
    here = Path(__file__).resolve().parent
    SWITCH.update(runpy.run_path(str(here / 'meadow_layout.py'))['SWITCH'])
    check_only = os.environ.get('CALYX_CHECK_LODS') == '1'
    updated = 0
    for folder, root in (('reach', '/Game/Hunt/Reach/Meshes/'), ('meadow', '/Game/Hunt/Meadow/Meshes/'),
                         ('foundry', '/Game/Hunt/Foundry/Meshes/')):
        folder = here.parent / 'assets' / folder / 'mesh'
        for f in sorted(folder.glob('*.lod1.reach')):
            name = f.name.split('.')[0]
            asset = unreal.load_asset(root + name)
            if not asset:
                raise RuntimeError(f"Required mesh missing: {name}")
            want = [source_triangles(folder / f'{name}.lod{i}.reach') for i in range(len(list(folder.glob(name + '.lod*.reach'))))]
            set_sizes(asset, name, source_radius(folder / (name + '.lod0.reach')), len(want), check_only)
            built = [asset.get_num_triangles(i) for i in range(asset.get_num_lods())]
            if len(built) != len(want) or any(not .97 * w <= b <= w for b, w in zip(built, want)):
                raise RuntimeError(f"{name}: {built} triangles by level, but ours have {want}")
            if not check_only and not unreal.EditorAssetLibrary.save_loaded_asset(asset, False):
                raise RuntimeError(f"Could not save {name}")
            unreal.log(f"REACH LODS {name}: {built}")
            updated += 1
    if updated == 0:
        raise RuntimeError("No multi-LOD assets found")
    unreal.log(f"REACH LODS {'VERIFIED' if check_only else 'UPDATED'}: {updated} meshes")


if __name__ == '__main__':
    update()
