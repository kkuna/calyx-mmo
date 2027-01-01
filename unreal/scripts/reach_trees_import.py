"""Reimports only the four trees, with the materials they already have. After a change to trees() in reach_build.py:

    <blender>/5.3/python/bin/python.exe scripts/reach_build.py -- trees
    python scripts/local_runtime.py reach_trees_import.py

reach_import.py does the same for everything in the Reach, and builds the materials anew.
"""
import array, os, struct, time
import unreal

HERE = os.path.dirname(os.path.abspath(__file__)); ART = os.path.join(os.path.dirname(HERE), 'assets', 'reach'); ROOT = '/Game/Hunt/Reach'
EAL = unreal.EditorAssetLibrary; T0 = time.time(); problems = []
MAT = {k: unreal.load_asset(ROOT + '/Materials/' + n) for k, n in (('bark', 'M_ReachBark'), ('leaf', 'M_ReachLeaf'))}
if not all(MAT.values()): raise RuntimeError('REACH TREES: run reach_import.py first')
source = open(os.path.join(HERE, 'reach_import.py'), encoding='utf-8').read(); exec(source[source.index('def lin(v)'):source.index('names = sorted(')], globals())
for n in ('SM_ReachOakA', 'SM_ReachOakB', 'SM_ReachPineA', 'SM_ReachPineB'):
    mesh(n); m = unreal.load_asset(ROOT + '/Meshes/' + n)
    unreal.log('REACH TREES %s: %s triangles by level' % (n, [m.get_num_triangles(i) for i in range(m.get_num_lods())]))
if problems: raise RuntimeError('REACH TREES: ' + '; '.join(problems))
unreal.log('REACH TREES IMPORT COMPLETE (%.0fs)' % (time.time() - T0))
