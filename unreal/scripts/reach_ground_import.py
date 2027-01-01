"""Reimports only the drawn ground of the first region, when its vertex colours have changed and its shape has not:

    <blender>/5.3/python/bin/python.exe scripts/valley_ground.py mesh
    python scripts/local_runtime.py reach_ground_import.py

Nothing solid is touched. When the shape changes, run valley_import.py instead: it replaces the collision too.
"""
import array, os, struct, time
import unreal

HERE = os.path.dirname(os.path.abspath(__file__)); ART = os.path.join(os.path.dirname(HERE), 'assets', 'reach'); ROOT = '/Game/Hunt/Reach'
EAL = unreal.EditorAssetLibrary; T0 = time.time(); problems = []
source = open(os.path.join(HERE, 'reach_import.py'), encoding='utf-8').read()
for first, last in (('def lin(v)', 'names = sorted('),):
    exec(source[source.index(first):source.index(last)], globals())
MAT = {'ground': unreal.load_asset(ROOT + '/Materials/M_ReachGround')}; assert MAT['ground'], 'run reach_import.py first'

box = lambda: [round(v) for c in (lambda b: (b.min, b.max))(unreal.load_asset(ROOT + '/Meshes/SM_ReachGround').get_bounding_box()) for v in (c.x, c.y, c.z)]
before = box(); mesh('SM_ReachGround')
if problems or box() != before: raise RuntimeError('REACH GROUND: the shape changed from %s to %s, so its collision no longer fits. Run valley_import.py. %s' % (before, box(), problems))
unreal.log('REACH GROUND IMPORT COMPLETE (%.0fs)' % (time.time() - T0))
