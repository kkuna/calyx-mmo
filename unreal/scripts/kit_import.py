"""Bring recorded fighting motion to the Seeker, one weapon at a time, from the animations of Epic's free Paragon characters.

    python scripts/kit_import.py Bow          retarget to Manny, copy into the game, write down which clip plays for which action
    python scripts/kit_import.py Bow --index  only the last step, after a change of the table below

The characters are free on Fab, each in a listing of its own (named in KITS below). Add one to any Unreal project with the Fab window of the
editor, and say where that project's Content folder is in the variable CALYX_KITS or in the one-line file cache/kits.txt. Without either,
the script looks in cache/fab-inspect/Content. It only reads from there, and takes the animations and the skeleton they need. The
models, materials, effects and sounds belong to another game's characters and stay where they are.

The clips are retargeted in a project of their own, cache/kit-import, and go to Content/Hunt/LocalKits/<weapon>, which Git ignores.
A weapon without its kit keeps its drawn poses. See design/battle-pose.md.
"""
from pathlib import Path
import json
import os
import sys

try:
    import unreal
except ImportError:
    unreal = None

MANNY = "/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple"
TARGET = "/Game/Hunt/LocalKits/{}/Clips"
ACTIONS = ("None Thrust1 Thrust2 Thrust3 Lunge Taunt Slam Dome Arrow Fire Frost Tear Volley MaulSwing MaulSmash Cleave Whirlwind Leap Overdrive "
           "PulseBolt PulseLob Blaze Tether Nova Beam MenderBolt HealBeam Circle Purge Mark Beacon").split()

# keys: a phase of our action and the second of the clip that belongs there. 0 press, 1 the blow lands, 2 recovery begins, 3 the action ends,
# 4 the follow-through is over. The seconds of our phases come from Config/Weapons.json, so the clip always lands on the server's moment.
# loads: until the blow lands the load clip plays, driven by the draw. aimed: at the blow the weapon points exactly where the player looks.
KITS = {
    "Bow": dict(
        listing="Paragon: Sparrow, https://www.fab.com/listings/7d76ddf0-d9ce-4d00-939e-d72793534d01",
        folder="ParagonSparrow/Characters/Heroes/Sparrow", mesh="Sparrow", load="RMB_Drawback", hold="RMB_Loop",
        moves=dict(
            Arrow=dict(clip="Primary_Fire_Med", keys=[(0, 0.02), (1, 0.02), (2, 0.12), (3, 0.38), (4, 0.50)]),
            Fire=dict(clip="R_Ability_Med_Fire", loads=True, keys=[(1, 0.02), (2, 0.12), (3, 0.37), (4, 0.55)]),
            Frost=dict(clip="RMB_Fire", loads=True, keys=[(1, 0.04), (2, 0.14), (3, 0.42), (4, 0.90)]),
            Tear=dict(clip="R_Ability_Slow_Fire", loads=True, keys=[(1, 0.02), (2, 0.12), (3, 0.38), (4, 0.75)]),
            Volley=dict(clip="Q_Ability", aimed=False, keys=[(0, 0.0), (0.55, 0.16), (1, 0.217), (2, 0.37), (3, 0.60), (4, 0.95)]),
        )),
    # Both hands on a long glaive. The shield moves (Lunge, Taunt, Dome and the guard) have no counterpart and keep their drawn poses.
    "Spear": dict(
        listing="Paragon: Feng Mao, https://www.fab.com/listings/af344d79-eca6-4b6c-aae9-87c617a27ba1",
        folder="ParagonFengMao/Characters/Heroes/FengMao", mesh="FengMao_GDC", shaft=dict(foot="weapon_butt_03", tip="weapon_bladeA_05", edge="weapon_bladeE_01"),
        moves=dict(
            Thrust1=dict(clip="Primary_A", keys=[(0, 0.0), (1, 0.215), (2, 0.27), (3, 0.48), (4, 0.80)]),
            Thrust2=dict(clip="Primary_B", keys=[(0, 0.0), (0.5, 0.035), (1, 0.105), (2, 0.16), (3, 0.40), (4, 0.70)]),
            Thrust3=dict(clip="Primary_C", keys=[(0, 0.0), (0.65, 0.05), (1, 0.115), (2, 0.17), (3, 0.50), (4, 0.95)]),
            Slam=dict(clip="Melee_B_Fast", keys=[(0, 0.09), (1, 0.283), (2, 0.34), (3, 0.47), (4, 0.60)]),
        )),
}


def inside():
    """In the scratch project's editor: retarget, clean, measure where the recorded weapon sat in the hands, save."""
    weapon = os.environ["CALYX_KIT"]
    kit, target_path = KITS[weapon], TARGET.format(weapon)
    source_path = "/Game/" + kit["folder"]
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    registry.scan_paths_synchronous(["/Game"], True)
    source, target = unreal.load_asset(f"{source_path}/Meshes/{kit['mesh']}"), unreal.load_asset(MANNY)
    if not (source and target):
        raise RuntimeError("The meshes did not load")
    library, tools, rigs = unreal.EditorAssetLibrary, unreal.AssetToolsHelpers.get_asset_tools(), f"/Game/Rigs/{weapon}"
    for path in (rigs, target_path):
        if library.does_directory_exist(path):
            library.delete_directory(path)
    ours = tools.create_asset("IK_Source", rigs, unreal.IKRigDefinition, unreal.IKRigDefinitionFactory())
    theirs = tools.create_asset("IK_Target", rigs, unreal.IKRigDefinition, unreal.IKRigDefinitionFactory())
    retargeter = tools.create_asset("RTG", rigs, unreal.IKRetargeter, unreal.IKRetargetFactory())
    unreal.IKRetargetBatchOperation.auto_generate_retarget_assets(source, target, ours, theirs, retargeter)
    wanted = sorted({*([kit["load"]] if "load" in kit else []), *([kit["hold"]] if "hold" in kit else []), *(m["clip"] for m in kit["moves"].values())})
    found = {str(a.asset_name): a for a in registry.get_assets_by_path(source_path + "/Animations", True)}
    missing = [w for w in wanted if w not in found]
    if missing:
        raise RuntimeError("Not in the pack: " + ", ".join(missing))
    batch = unreal.IKRetargetBatchOperationInputs()
    for key, value in dict(assets_to_retarget=[found[w] for w in wanted], source_mesh=source, target_mesh=target, ik_retarget_asset=retargeter,
                           target_path=target_path, include_referenced_assets=False, overwrite_existing_files=True).items():
        batch.set_editor_property(key, value)
    pairs = {}
    for result in unreal.IKRetargetBatchOperation.run_batch_retarget_with_results(batch):
        before = result.get_editor_property("source_asset")
        if result.get_editor_property("status") != unreal.IKRetargetBatchAssetStatus.RETARGETED:
            raise RuntimeError(f"{before.asset_name}: {result.get_editor_property('reason')}")
        pairs[str(before.asset_name)] = (before.get_asset(), result.get_editor_property("retargeted_asset").get_asset())

    def bone(which, clip, second, name):
        options = unreal.AnimPoseEvaluationOptions()
        options.set_editor_property("optional_skeletal_mesh", (source, target)[which])
        return unreal.AnimPoseExtensions.get_bone_pose(unreal.AnimPoseExtensions.get_anim_pose_at_time(pairs[clip][which], second, options), name, unreal.AnimPoseSpaces.WORLD)

    def into(hand, vector):
        return list(hand.rotation.inversed().rotate_vector(vector).to_tuple())
    facts = {}
    if weapon == "Bow":
        hold, load = kit["hold"], kit["load"]
        nock, grip = bone(0, hold, 0, "arrow_nock").translation, bone(0, hold, 0, "bow_base").translation
        limbs = bone(0, hold, 0, "bow_shaft_top_03").translation - bone(0, hold, 0, "bow_shaft_bott_03").translation
        left, right = bone(1, hold, 0, "hand_l"), bone(1, hold, 0, "hand_r")
        facts["grip_forward"] = into(left, (grip - nock).normal())
        facts["grip_up"] = into(left, limbs.normal())
        facts["nock"] = into(right, nock - bone(0, hold, 0, "hand_r").translation)
        # The second of the draw at which her string is as far back, for its length, as ours is at each tenth.
        length = pairs[load][0].get_play_length()
        steps = [length * i / 120 for i in range(121)]
        back = [(bone(0, load, t, "arrow_nock").translation - bone(0, load, t, "bow_base").translation).length() for t in steps]
        full = max(back)
        facts["load_at"] = [next((t for t, b in zip(steps, back) if b >= 16 + (full - 16) * d / 10 - 0.05), length) for d in range(11)]
    else:
        facts["load_at"] = [0.0] * 11
    if "shaft" in kit:
        # Where the recorded weapon points and where the hands are on it, sixty times a second.
        names, facts["shafts"] = kit["shaft"], {}
        for name, (before, _) in pairs.items():
            rows = dict(turn=[], right=[], left=[], on_right=[], on_left=[])
            for n in range(int(before.get_play_length() * 60) + 1):
                at = n / 60
                foot, tip, edge = (bone(0, name, at, names[k]).translation for k in ("foot", "tip", "edge"))
                up = (tip - foot).normal()
                side = (edge - foot) - up * (edge - foot).dot(up)
                rows["turn"].append(list(unreal.MathLibrary.make_rot_from_xz(up, side * -1).quaternion().to_tuple()))
                for hand in ("right", "left"):
                    out = bone(0, name, at, "hand_" + hand[0]).translation - foot
                    far = (out - up * out.dot(up)).length()
                    rows[hand].append(out.dot(up))
                    rows["on_" + hand].append(min(max((34 - far) / 14, 0), 1))
            for key in ("on_right", "on_left"): # a hand lets go and takes hold over a few pictures
                was = rows[key]
                rows[key] = [sum(was[max(n - 3, 0):n + 4]) / len(was[max(n - 3, 0):n + 4]) for n in range(len(was))]
            facts["shafts"][name] = rows
            facts["shaft_length"] = (tip - foot).length()
    for _, clip in pairs.values():
        for track in unreal.AnimationLibrary.get_animation_notify_track_names(clip):
            unreal.AnimationLibrary.remove_animation_notify_track(clip, track)
        unreal.AnimationLibrary.remove_all_curve_data(clip)
        clip.set_editor_property("curve_compression_settings", unreal.load_asset("/Engine/Animation/DefaultAnimCurveCompressionSettings"))
        if not library.save_loaded_asset(clip, False):
            raise RuntimeError("Could not save " + clip.get_name())
    Path(os.environ["CALYX_KIT_FACTS"]).write_text(json.dumps(facts, indent=1), encoding="utf-8")
    unreal.log(f"KIT IMPORT OK {len(pairs)}")


def index():
    """In the game's own editor: one asset that says which clip plays when."""
    weapon = os.environ["CALYX_KIT"]
    kit, facts = KITS[weapon], json.loads(Path(os.environ["CALYX_KIT_FACTS"]).read_text(encoding="utf-8"))
    library, path, name = unreal.EditorAssetLibrary, f"/Game/Hunt/LocalKits/{weapon}", f"DA_Kit_{weapon}"
    unreal.AssetRegistryHelpers.get_asset_registry().scan_paths_synchronous([path], True)
    if library.does_asset_exist(f"{path}/{name}"):
        asset = unreal.load_asset(f"{path}/{name}")
    else:
        factory = unreal.DataAssetFactory()
        factory.set_editor_property("data_asset_class", unreal.CalyxKit)
        asset = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, path, unreal.CalyxKit, factory)
    used = [*([kit["load"]] if "load" in kit else []), *dict.fromkeys(m["clip"] for m in kit["moves"].values())]
    clips = [unreal.load_asset(f"{path}/Clips/{c}") for c in used]
    if not all(isinstance(c, unreal.AnimSequence) for c in clips):
        raise RuntimeError("A clip is missing. Run the whole import")
    moves = []
    for action, m in kit["moves"].items():
        row = unreal.CalKitMove()
        for key, value in dict(action=ACTIONS.index(action), clip=used.index(m["clip"]), loads=m.get("loads", False), aimed=m.get("aimed", True),
                               keys=[unreal.Vector2D(*k) for k in m["keys"]]).items():
            row.set_editor_property(key, value)
        moves.append(row)
    if "shafts" in facts:
        shafts = []
        for name in used:
            row = unreal.CalKitShaft()
            row.set_editor_property("turn", [unreal.Quat(*q) for q in facts["shafts"][name]["turn"]])
            for key in ("right", "left", "on_right", "on_left"):
                row.set_editor_property(key, facts["shafts"][name][key])
            shafts.append(row)
        asset.set_editor_property("shafts", shafts)
        asset.set_editor_property("shaft_length", facts["shaft_length"])
    for key, value in dict(clips=clips, moves=moves, load=0, load_at=facts["load_at"], **{k: unreal.Vector(*facts[k]) for k in ("grip_forward", "grip_up", "nock") if k in facts}).items():
        asset.set_editor_property(key, value)
    if not library.save_loaded_asset(asset, False):
        raise RuntimeError("The index was not saved")
    unreal.log(f"KIT INDEX OK {weapon}: {len(clips)} clips, {len(moves)} actions")


def outside(weapon, only_index):
    import shutil
    import subprocess
    from local_runtime import BASE, CACHE, QUIET, ROOT, SHADOW, editor_script
    from run_slots import Job, Turn
    kit, project = KITS[weapon], CACHE / "kit-import"
    here, content, facts = ROOT / "Calyx/Content/Hunt/LocalKits" / weapon, project / "Content", project / f"{weapon}.json"
    os.environ.update(CALYX_KIT=weapon, CALYX_KIT_FACTS=str(facts))
    if not only_index:
        note = CACHE / "kits.txt"
        source = Path(os.environ.get("CALYX_KITS") or (note.read_text(encoding="utf-8-sig").strip().strip('"') if note.is_file() else CACHE / "fab-inspect/Content")) / kit["folder"]
        if not (source / "Animations").is_dir():
            raise SystemExit(f"{source} has no Animations. Add {kit['listing']} to a project with the editor's Fab window, and name that project's Content "
                             f"folder in CALYX_KITS or {note}.\nThe game plays without it, with its drawn poses.")

        def copy(a, b):
            if not b.is_file() or b.stat().st_size != a.stat().st_size:
                b.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(a, b)
        for part in ("Animations", "Meshes"):
            for file in (source / part).rglob("*.uasset"):
                copy(file, content / kit["folder"] / file.relative_to(source))
        for file in (ROOT / "Calyx/Content/Characters/Mannequins/Meshes").glob("*.uasset"):
            copy(file, content / "Characters/Mannequins/Meshes" / file.name)
        (project / "KitImport.uproject").write_text(json.dumps({
            "FileVersion": 3, "EngineAssociation": "5.9", "Description": "Scratch project of scripts/kit_import.py", "DisableEnginePluginsByDefault": True,
            "Plugins": [{"Name": n, "Enabled": True} for n in ("PythonScriptPlugin", "EditorScriptingUtilities", "IKRig", "ControlRig", "FullBodyIK", "ACLPlugin",
                                                              "TextureFormatOodle", "AnimationData")]}, indent=1), encoding="utf-8")
        log = project / f"import-{weapon}.log"
        with Turn("kit_import.py", alone=True):
            job = Job()
            child = subprocess.Popen([str(SHADOW / "UnrealEditor-Cmd.exe"), str(project / "KitImport.uproject"), "-run=pythonscript",
                                      "-script=" + str(Path(__file__).resolve()), "-nullrhi", *QUIET, "-nosound", "-abslog=" + str(log)], cwd=BASE,
                                     env=dict(os.environ, CALYX_KIT_STEP="retarget", **{"UE-LocalDataCachePath": str(CACHE / "ddc")}),
                                     stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, creationflags=subprocess.CREATE_NO_WINDOW)
            job.add(child)
            code = child.wait()
            lines = log.read_text(encoding="utf-8", errors="replace").splitlines() if log.is_file() else []
            if not any("KIT IMPORT OK" in line for line in lines):
                print("\n".join([line for line in lines if "Error" in line][-25:]))
                raise SystemExit(f"The retarget failed with exit code {code}. See {log}")
            print(next(line for line in reversed(lines) if "KIT IMPORT OK" in line))
            shutil.rmtree(here / "Clips", ignore_errors=True)
            shutil.copytree(content / "Hunt/LocalKits" / weapon / "Clips", here / "Clips")
    os.environ["CALYX_KIT_STEP"] = "index"
    editor_script("kit_index.py")


if unreal is not None:
    dict(retarget=inside, index=index)[os.environ["CALYX_KIT_STEP"]]()
elif __name__ == "__main__":
    import argparse
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("weapon", choices=list(KITS))
    parser.add_argument("--index", action="store_true")
    chosen = parser.parse_args()
    outside(chosen.weapon, chosen.index)
