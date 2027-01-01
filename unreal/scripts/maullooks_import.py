# Imports the looks of the Shock-Maul into /Game/Hunt/ShockMaul: three meshes, one palette, and a fourth finish for Uncommon on the common mesh. From game/unreal: python scripts/local_runtime.py maullooks_import.py
# Safe to run again: it rebuilds the same assets and touches nothing outside that folder. Reads assets/shockmaul (made by maullooks_build.py). Ends with STAFFLOOKS IMPORT OK: ShockMaul.
# The maul's files and its material have the same form as the staffs', so their importer does the work.
import os, unreal
try: HERE = os.path.dirname(os.path.abspath(__file__))
except NameError: HERE = os.path.normpath(os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), '..', 'scripts'))
os.environ.pop('CALYX_STAFF', None)  # that choice is between the staffs
path = os.path.join(HERE, 'stafflooks_import.py')
with open(path, encoding='utf-8') as f: text = f.read()
exec(compile(text, path, 'exec'), dict(__file__=path, __name__='maullooks', KIT=dict(ShockMaul='shockmaul')))
