# Imports the looks of the Hunter Bow into /Game/Hunt/HunterBow: three meshes, and a fourth finish for Uncommon on the common one. From game/unreal: python scripts/local_runtime.py bowlooks_import.py
# Safe to run again: it rebuilds the same assets and touches nothing outside that folder. Reads assets/hunterbow (made by bowlooks_build.py). Ends with SPEARLOOKS IMPORT OK.
# The bow's files have the same form as the spear's, so the spear's importer does the work.
import os, unreal
try: HERE = os.path.dirname(os.path.abspath(__file__))
except NameError: HERE = os.path.normpath(os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), '..', 'scripts'))
path = os.path.join(HERE, 'spearlooks_import.py')
with open(path, encoding='utf-8') as f: text = f.read()
exec(compile(text, path, 'exec'), dict(__file__=path, __name__='bowlooks', KIT=dict(name='HunterBow', folder='hunterbow', slot='Bow', build='bowlooks_build.py', dye=(.024, .086, .030))))
