"""Reads an exported FBX the way Unreal's importer does and compares it with Manny. No Unreal needed.

blender -b --factory-startup --python scripts/seeker_check.py -- assets/seeker/import/SKM_Seeker.fbx
"""
import sys; from pathlib import Path; sys.path.insert(0, str(Path(__file__).parent))
from seeker_common import *
from io_scene_fbx import parse_fbx
def kids(e, name): return [c for c in e.elems if c.id == name]
def kid(e, name): return (kids(e, name) or [None])[0]
bad = 0
def expect(ok, text):
    global bad; bad += not ok; print(('ok    ' if ok else 'FAIL  ') + text)
for file in args():
    root, version = parse_fbx.parse(file); objs, conns = kid(root, b'Objects'), kid(root, b'Connections')
    print('==', file, version, f'{Path(file).stat().st_size/1e6:.1f} MB')
    settings = {p.props[0].decode(): p.props[4:] for p in kid(kid(root, b'GlobalSettings'), b'Properties70').elems}
    expect(abs(settings['UnitScaleFactor'][0] - 1) < 1e-6, f"unit is a centimetre ({settings['UnitScaleFactor'][0]})")
    expect((settings['UpAxis'][0], settings['FrontAxis'][0], settings['FrontAxisSign'][0]) == (2, 1, -1), f"Z up, front -Y {settings['UpAxis'][0], settings['FrontAxis'][0], settings['FrontAxisSign'][0]}")
    name = lambda e: e.props[1].split(b'\x00')[0].decode()
    models = {e.props[0]: e for e in kids(objs, b'Model')}
    parent = {c.props[1]: c.props[2] for c in kids(conns, b'C') if c.props[1] in models and (c.props[2] in models or c.props[2] == 0)}
    pose = {}
    for p in kids(objs, b'Pose'):
        for n in kids(p, b'PoseNode'): pose[kid(n, b'Node').props[0]] = np.array(kid(n, b'Matrix').props[0]).reshape(4, 4).T
    bones = {name(e): i for i, e in models.items() if e.props[2] == b'LimbNode'}
    expect(set(bones) == set(BONE), f'{len(bones)} bones, same names as Manny')
    F = np.diag([1, -1, 1, 1.]); worst = [0, 0, 0]
    for n, i in bones.items():
        U = F @ pose[i] @ F; M = np.array(FLIP @ frame(BONE[n]) @ FLIP)
        worst = [max(worst[0], np.linalg.norm(U[:3, 3] - M[:3, 3])), max(worst[1], np.degrees(np.linalg.norm(U[:3, :3] - M[:3, :3]))), max(worst[2], abs(np.linalg.norm(U[:3, :3], axis=0) - 1).max())]
        p = BONE[n]['parent']; want = REF[p]['name'] if p >= 0 else 'Armature'
        if name(models[parent[i]]) != want: expect(False, f'{n} hangs from {name(models[parent[i]])}')
    expect(worst[0] < 0.01 and worst[1] < 0.05 and worst[2] < 1e-3, 'bind pose matches: worst %.4f cm, %.4f deg, scale %.5f' % tuple(worst))
    for g in kids(objs, b'Geometry'):
        V = np.array(kid(g, b'Vertices').props[0]).reshape(-1, 3); idx = np.array(kid(g, b'PolygonVertexIndex').props[0]); tris = (idx < 0).sum()
        print(f'      {name(g)}: {len(V)} vertices, {tris} triangles, box {V.min(0).round(1)} to {V.max(0).round(1)}')
        expect(len(idx) == tris * 3, 'all triangles')
        expect(V[:, 2].min() > -1.0 and V[:, 2].max() < 215 and abs(V[:, 0]).max() < 75, 'stands in Manny\'s space')
        seen = np.zeros(len(V)); count = np.zeros(len(V), int)
        for d in kids(objs, b'Deformer'):
            if d.props[2] == b'Cluster' and kid(d, b'Indexes'):
                owner = None
                i = np.array(kid(d, b'Indexes').props[0]); w = np.array(kid(d, b'Weights').props[0]); ok = i < len(V); seen[i[ok]] += w[ok]; count[i[ok]] += 1
        if len(kids(objs, b'Geometry')) == 1: expect(abs(seen - 1).max() < 0.02 and count.max() <= 4, f'weights sum to one, at most {count.max()} bones a vertex')
sys.stdout.flush()
if bad: raise SystemExit(f'{bad} checks failed')
print('all checks passed')
