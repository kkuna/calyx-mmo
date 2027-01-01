# Rebuilds /Game/Hunt/BattleFx/M_BattleFxGround in place and writes nothing else:  python scripts/local_runtime.py battlefx_ground_import.py
# For changes to LIFT, CREST or GROUND in battlefx_import.py, which does the work. local_runtime.py takes script names only, so the short way has a name.
import os
path = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'battlefx_import.py')
exec(compile(open(path, encoding='utf-8').read(), path, 'exec'), {'__file__': path, '__name__': '__main__', 'GROUND_ONLY': True})
