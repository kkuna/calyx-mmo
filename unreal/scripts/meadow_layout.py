"""Writes what EmeraldReach.cpp plants, with the variant and colouring of every clump, to assets/meadow/work/.

python scripts/meadow_layout.py [source.cpp] [tag]     defaults: the real file, 'new'. About 5 seconds, Unreal stays closed.
Compiles the layout block through reach_layout.py and leaves assets/reach alone.
"""
import array, contextlib, io, json, os, re, sys
sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE); import reach_layout as L
WORK = os.path.join(os.path.dirname(HERE), 'assets', 'meadow', 'work')
SWITCH = {'Seed': (9, 20), 'Blade': (8, 20), 'Daisy': (9, 22), 'Poppy': (9, 22), 'Bell': (9, 22), 'Butter': (8, 20)}  # metres at which each coarser LOD takes over
OLD = {'GrassShort': (8,), 'Grass': (8, 20), 'Fern': (9, 22), 'Clover': (8,)}  # as in reach_lods.py
def switch(mesh): return next((v for k, v in (SWITCH if 'Meadow' in mesh else OLD).items() if k in mesh), (9,))

def main(cpp=None, tag='new'):
    L.CPP = cpp or L.CPP; L.OUT = os.path.join(WORK, 'layout-' + tag); s = open(L.CPP, encoding='utf-8').read(); real = L.block; kinds = L.kinds()
    table = {k: re.findall(r'TEXT\("(\w+)"\)', v) for k, v in re.findall(r'\{ Reach::(\w+), \{ ((?:TEXT\("SM_Meadow\w+"\)(?:, )?)+) \} \}', s)}
    meshes = {k: table.get(k, ['SM_Reach' + k]) for k in kinds}; counts = ', '.join(str(len(meshes[k])) for k in kinds)
    paint = s[s.index('enum EPaint'):s.index('FColor Repaint')]; has = 'int32 Variant(' in s
    L.block = lambda: real() + paint  # PaintAt sits just outside the block
    L.MAIN = L.MAIN.replace('float V[10]', 'static const int N[] = { %s }; FVector2D Q(P.X, P.Y); float V[12]' % counts, 1).replace('(float)S.Z }; fwrite(V, 4, 10, F)', '(float)S.Z, (float)(%s), (float)PaintAt(K, Q) }; fwrite(V, 4, 12, F)' % ('N[K] > 1 ? Reach::Variant(Q, N[K]) : 0' if has else '0'), 1)
    L.kinds = lambda: kinds; keep = json.dump; L.json.dump = lambda *a, **k: None
    try:
        with contextlib.redirect_stdout(io.StringIO()): L.main.__globals__['range'] = lambda a, b, c: range(0); L.main()
    finally: L.json.dump = keep
    a = array.array('f'); a.frombytes(open(os.path.join(L.OUT, 'places.bin'), 'rb').read()); os.replace(os.path.join(L.OUT, 'places.bin'), os.path.join(WORK, f'places-{tag}.bin')); rows = list(zip(*[iter(a)] * 12))
    json.dump(dict(kinds=kinds, meshes=meshes, paints=['Plain', 'Pink', 'Ivory', 'Pale', 'Lush', 'Gold'], switch={m: switch(m) for k in kinds[kinds.index('GrassA'):] for m in meshes[k]}), open(os.path.join(WORK, f'places-{tag}.json'), 'w'), indent=1)
    return kinds, meshes, rows

if __name__ == '__main__':
    kinds, meshes, rows = main(*sys.argv[1:]); n = {}
    for r in rows:
        if r[0] >= kinds.index('GrassA'): m = meshes[kinds[int(r[0])]][int(r[10])]; n[m] = n.get(m, 0) + 1
    print(sum(n.values()), 'plants', n)
