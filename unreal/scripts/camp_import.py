# Imports Sunreach into /Game/Hunt/Camp: the town from camp_build.py, and the camp and the western sites written out by their own builders.
# Run inside the Unreal editor or its Python commandlet, with rendering allowed. Re-run any time: it overwrites that folder, and the
# ground mesh when the lane has moved. Needs workshop_import.py and relay_import.py to have run. It adds no material or texture.
import array, math, os, struct, time
import unreal
HERE = os.path.dirname(os.path.abspath(__file__)); ASSETS = os.path.join(os.path.dirname(HERE), 'assets'); ART = os.path.join(ASSETS, 'camp', 'mesh'); ROOT = '/Game/Hunt/Camp'; EAL = unreal.EditorAssetLibrary; T0 = time.time()
SKIN = dict(frame='/Game/Hunt/Workshop/Materials/M_WorkshopFrame', cloth='/Game/Hunt/Workshop/Materials/M_WorkshopCloth', stone='/Game/Hunt/Workshop/Materials/M_WorkshopStone', hull='/Game/Hunt/Relay/Materials/M_RelayCasing',
    sway='/Game/Hunt/Relay/Materials/M_RelayCloth', glow='/Game/Hunt/Relay/Materials/M_RelayGlow', ground='/Game/Hunt/Reach/Materials/M_ReachGround')
MAT = {k: unreal.load_asset(v) for k, v in SKIN.items()}; lost = [k for k, v in MAT.items() if not v]; assert not lost, 'run workshop_import.py, relay_import.py and reach_import.py first: %s' % lost
unreal.SystemLibrary.execute_console_command(None, 'Calyx.BakeCamp'); unreal.SystemLibrary.execute_console_command(None, 'Calyx.BakeWest')
def lin(v): return v / 12.92 if v <= .04045 else ((v + .055) / 1.055) ** 2.4
LIN = [lin(i / 255.) for i in range(256)]  # the mesh builder stores colours as sRGB bytes, the shader reads the bytes
def mesh(path, root):
    name = os.path.basename(path).split('.')[0]; d = open(path, 'rb').read(); magic, count = struct.unpack_from('<4sI', d); assert magic == b'RCH1', path
    dm = unreal.DynamicMesh(); V, V2, C, I = unreal.Vector, unreal.Vector2D, unreal.LinearColor, unreal.IntVector; it = lambda a, w: zip(*[iter(a)] * w); o = 8; keys = []; total = 0
    for k in range(count):
        key, nv, nt = struct.unpack_from('<16sII', d, o); o += 24; keys.append(key.rstrip(b'\0').decode()); got = []
        for w in (3, 3, 2, 4): a = array.array('f'); a.frombytes(d[o:o + nv * w * 4]); o += nv * w * 4; got.append(a)
        t = array.array('I'); t.frombytes(d[o:o + nt * 12]); o += nt * 12; total += nt; p, n, uv, c = got; b = unreal.GeometryScriptSimpleMeshBuffers()
        b.set_editor_property('vertices', [V(*x) for x in it(p, 3)]); b.set_editor_property('normals', [V(*x) for x in it(n, 3)]); b.set_editor_property('uv0', [V2(*x) for x in it(uv, 2)])
        b.set_editor_property('vertex_colors', [C(LIN[int(r * 255 + .5)], LIN[int(g * 255 + .5)], LIN[int(b_ * 255 + .5)], a) for r, g, b_, a in it(c, 4)]); b.set_editor_property('triangles', [I(x, z, y) for x, y, z in it(t, 3)])
        unreal.GeometryScript_MeshEdits.append_buffers_to_mesh(dm, b, k)
    solid = not {'sway', 'glow'} & set(keys); opt = unreal.GeometryScriptCreateNewStaticMeshAssetOptions() # cloth that moves is masked and casts nothing
    for k, v in dict(enable_collision=False, enable_recompute_normals=False, enable_recompute_tangents=True, enable_nanite=solid).items(): opt.set_editor_property(k, v)
    if solid: ns = opt.get_editor_property('nanite_settings'); ns.set_editor_property('enabled', True); opt.set_editor_property('nanite_settings', ns)
    path = root + '/' + name
    if EAL.does_asset_exist(path): EAL.delete_asset(path)
    unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(dm, path, opt); sm = unreal.load_asset(path); assert sm, 'mesh was not created: ' + name
    sm.set_editor_property('static_materials', [unreal.StaticMaterial(material_interface=MAT[k], material_slot_name=k) for k in keys]); EAL.save_asset(path, False); return total
names = sorted(f for f in os.listdir(ART) if f.endswith('.reach')); need = {'SM_Sunreach' + n for n in 'Hall House Bunks Trader Tower Well WestGate EastGate Garden Dyer Fences Lamps Stir Camp'.split()} | {'SM_West' + n for n in 'Span Yard Wreck Watch Verge'.split()}
short = need - {n.split('.')[0] for n in names}; assert not short, 'missing: %s. Run camp_build.py, and build the editor for the bake commands' % sorted(short)
total = sum(mesh(os.path.join(ART, n), ROOT) for n in names); mesh(os.path.join(ASSETS, 'reach', 'mesh', 'SM_ReachGround.lod0.reach'), '/Game/Hunt/Reach/Meshes')
unreal.log('CAMP IMPORT COMPLETE: %d meshes, %d triangles, and the ground, in %.0f s' % (len(names), total, time.time() - T0))
