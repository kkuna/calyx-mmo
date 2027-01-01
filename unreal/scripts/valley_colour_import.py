"""Reimports only the drawn pieces of the valley whose colours changed, when no shape did:

    python scripts/planting_check.py
    <blender>/5.3/python/bin/python.exe scripts/valley_ground.py mesh
    python scripts/local_runtime.py valley_colour_import.py

Nothing solid is touched, so the navigation stays good. When a shape changed it stops, and valley_import.py has to run instead.
"""
import array, os, struct, time
import unreal

HERE = os.path.dirname(os.path.abspath(__file__)); ART = os.path.join(os.path.dirname(HERE), 'assets', 'valley'); ROOT = '/Game/Hunt/Valley'
EAL = unreal.EditorAssetLibrary; T0 = time.time(); TODO = os.path.join(ART, 'work', 'changed.txt')
source = open(os.path.join(HERE, 'reach_import.py'), encoding='utf-8').read(); exec(source[source.index('def lin(v)'):source.index('SOLID = (')], globals())
source = open(os.path.join(HERE, 'valley_import.py'), encoding='utf-8').read(); exec(source[source.index('NEW = unreal.'):source.index('def solid(name)')], globals())
MAT = {'valley': unreal.load_asset(ROOT + '/Materials/M_ValleyGround')}; assert MAT['valley'], 'run valley_import.py first'

names = open(TODO).read().split(); other = [n for n in names if not n.startswith('SM_ValleyGround_')]
if other: raise RuntimeError('VALLEY COLOURS: these changed too, so run valley_import.py: ' + ', '.join(other))
def box(n): b = unreal.load_asset(ROOT + '/Meshes/' + n).get_bounding_box(); return [round(v) for c in (b.min, b.max) for v in (c.x, c.y, c.z)]
for n in names:
    before = box(n); drawn(n)
    if box(n) != before: raise RuntimeError('VALLEY COLOURS: %s changed shape. Run valley_import.py' % n)
os.remove(TODO)
unreal.log('VALLEY COLOUR IMPORT COMPLETE: %d pieces (%.0fs)' % (len(names), time.time() - T0))
