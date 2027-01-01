# Imports prepared hunt sound WAV assets into /Game/Hunt/Sound/* in Unreal Engine 5.9.
# Self-contained: if assets/sound/manifest.json or any WAV is missing, invokes sound_prep.py first.
# Run via UnrealEditor-Cmd.exe -ExecutePythonScript=".../scripts/sound_import.py" (no extra plugins required).

import importlib.util
import json
import os
import unreal

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
HUNT_ROOT = os.path.dirname(SCRIPT_DIR)
SOUND_DIR = os.path.join(HUNT_ROOT, "assets", "sound")
MANIFEST_PATH = os.path.join(SOUND_DIR, "manifest.json")
PREP_SCRIPT = os.path.join(SCRIPT_DIR, "sound_prep.py")
DEST_PATH = "/Game/Hunt/Sound"


def run_prep_in_process():
    spec = importlib.util.spec_from_file_location("hunt_sound_prep", PREP_SCRIPT)
    if spec is None or spec.loader is None:
        raise RuntimeError("Unable to load prep script: " + PREP_SCRIPT)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod.prepare_all()


def ensure_prepared_wavs():
    need_prep = not os.path.isfile(MANIFEST_PATH)
    manifest = None
    if not need_prep:
        with open(MANIFEST_PATH, "r", encoding="utf-8") as fh:
            manifest = json.load(fh)
        for entry in manifest.get("assets", []):
            wav_path = os.path.join(SOUND_DIR, entry["wav_file"])
            if not os.path.isfile(wav_path):
                need_prep = True
                break

    if need_prep:
        unreal.log("SOUND_IMPORT: prepared WAVs missing; running sound_prep.prepare_all()")
        prepared = run_prep_in_process()
        unreal.log(f"SOUND_PREP: prepared {len(prepared)} WAV files in {SOUND_DIR}")
        with open(MANIFEST_PATH, "r", encoding="utf-8") as fh:
            manifest = json.load(fh)

    return manifest


def import_all():
    manifest = ensure_prepared_wavs()
    entries = manifest.get("assets", [])
    if not entries:
        raise RuntimeError("No sound assets found in " + MANIFEST_PATH)

    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    eal = unreal.EditorAssetLibrary

    tasks = []
    for entry in entries:
        wav_path = os.path.join(SOUND_DIR, entry["wav_file"])
        if not os.path.isfile(wav_path):
            raise FileNotFoundError("Missing prepared WAV: " + wav_path)

        task = unreal.AssetImportTask()
        task.filename = wav_path
        task.destination_path = DEST_PATH
        task.destination_name = entry["asset_name"]
        task.replace_existing = True
        task.replace_existing_settings = True
        task.automated = True
        task.save = True
        tasks.append(task)

    asset_tools.import_asset_tasks(tasks)

    imported_count = 0
    missing = []
    for entry in entries:
        asset_path = f"{DEST_PATH}/{entry['asset_name']}"
        sw = unreal.load_asset(asset_path)
        if not sw:
            missing.append(asset_path)
            continue

        # Configure looping flag explicitly (true for SW_AmbienceForest, false for one-shots).
        sw.set_editor_property("looping", bool(entry.get("looping", False)))
        eal.save_asset(asset_path, False)
        imported_count += 1
        unreal.log(
            f"SOUND_IMPORT: {asset_path} (looping={bool(entry.get('looping', False))}, "
            f"dur={entry.get('duration_s', 0)}s)"
        )

    if missing:
        raise RuntimeError("Failed to import SoundWave assets: " + ", ".join(missing))

    unreal.log(f"SOUND_IMPORT COMPLETE: {imported_count} assets in {DEST_PATH}")


if __name__ == "__main__":
    import_all()
