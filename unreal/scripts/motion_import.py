"""Bring the motion-captured movement clips of Epic's Game Animation Sample to the Seeker.

    python scripts/motion_import.py            everything: copy, retarget to Manny, copy into the game, build the index
    python scripts/motion_import.py --few      a dozen clips only, to try a change of the script
    python scripts/motion_import.py --index    only build the index again, after a change of CalyxMotion

The sample is free. Add it to your Epic account and create its project with the Epic Games Launcher ("Game Animation Sample",
Unreal 5.9). Say where it is in the variable CALYX_MOTION_SAMPLE, or in the one-line file cache/motion-sample.txt, for example
    C:/Users/kunic/Documents/Unreal Projects/GameAnimationSample
It is only read: the clips are copied to a project of their own, cache/motion-import, and worked on there.

The sample's clips are made for Epic's UEFN mannequin. Epic's own retargeter in the sample turns them into clips for the UE5
mannequin, whose bones the Seeker copies. The result goes to Content/Hunt/LocalMotion, which Git ignores. See design/movement.md.
"""
from pathlib import Path
import json
import os
import re
import sys
import time

try:
    import unreal
except ImportError:
    unreal = None

TARGET = "/Game/Hunt/LocalMotion/Clips"
MANNY = "/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple"
SOURCE = "/Game/Characters/UEFN_Mannequin"
FOLDERS = ("Idle", "Walk", "Run", "Sprint", "Jump")
WANTED = re.compile(r"M_Neutral_(Stand_(Idle|Turn)|(Walk|Run|Sprint)_(Loop|Start|Stop|Pivot|Turn|Arc|Reface|Box|Circle)"
                    r"|Transition|Jump_(F_|Loop|(B|LL|RL)_Start))")
UNWANTED = re.compile(r"offset|Cliff|Across|Roll|Stumble|backstep|Loop_Strafe")
FEW = re.compile(r"M_Neutral_(Stand_Idle_Loop|Stand_Turn_090_L|(Walk|Run|Sprint)_Loop_F|Run_Loop_LL|Run_Start_F_Lfoot|Run_Stop_F_Lfoot"
                 r"|Run_Pivot_F_B_Lfoot|Run_Turn_L_180_Lfoot|Jump_F_Start_Run_Lfoot|Jump_Loop_Fall)")


def inside():
    """In the scratch project's editor: retarget, take out what belongs to the sample's own blueprints, save."""
    todo = json.loads(Path(os.environ["CALYX_MOTION_LIST"]).read_text(encoding="utf-8"))
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    registry.scan_paths_synchronous(["/Game"], True)
    source, target = unreal.load_asset(SOURCE + "/Meshes/SKM_UEFN_Mannequin"), unreal.load_asset(MANNY)
    rig = unreal.load_asset("/Game/Characters/UE5_Mannequins/Rigs/RTG_UEFN_to_UE5_Mannequin")
    if not (source and target and rig):
        raise RuntimeError("The meshes or the retargeter did not load")
    # The retargeter lengthens the way the root and the hips go by the difference in height, but leaves the feet where they were.
    # After two seconds of running they would be 40 cm behind and the legs out of reach. So that the way stays what it was:
    poses = unreal.AnimPoseExtensions
    share = 1.0
    controller = unreal.IKRetargeterController.get_controller(rig)
    pelvis = [c for c in (controller.get_op_controller(i) for i in range(controller.get_num_retarget_ops())) if isinstance(c, unreal.IKRetargetPelvisMotionController)][0]

    def keep_way(upright):
        settings = pelvis.get_settings()
        settings.set_editor_property("scale_horizontal", share)
        settings.set_editor_property("scale_vertical", share if upright else 1.0)
        settings.set_editor_property("affect_ik_horizontal", 0.0)  # or the feet would be moved by the same correction
        settings.set_editor_property("affect_ik_vertical", 0.0)
        pelvis.set_settings(settings)

    # The goals of the hands stay on that longer way, so they would be dragged ahead of her, half a metre after two seconds, and the chest after
    # them. The arms have the right angles without any goal.
    runs = [c for c in (controller.get_op_controller(i) for i in range(controller.get_num_retarget_ops())) if isinstance(c, unreal.IKRetargetRunIKRigController)][0]
    settings = runs.get_settings()
    limbs = [limb.copy() for limb in settings.get_editor_property("chains")]
    for limb in limbs:
        limb.set_editor_property("enable_ik", str(limb.get_editor_property("target_chain_name")).endswith("Leg"))
    settings.set_editor_property("chains", limbs)
    runs.set_settings(settings)

    def seam(clip):
        """How far the hands are from where they began after one time round, seen from the hips."""
        ends = [poses.get_anim_pose_at_time(clip, t, unreal.AnimPoseEvaluationOptions()) for t in (0, clip.get_play_length())]
        at = lambda pose, bone: poses.get_bone_pose(pose, bone, unreal.AnimPoseSpaces.WORLD).translation
        return max(((at(ends[0], hand) - at(ends[0], "pelvis")) - (at(ends[1], hand) - at(ends[1], "pelvis"))).length() for hand in ("hand_l", "hand_r"))

    def way(clip):
        ends = [poses.get_bone_pose(poses.get_anim_pose_at_time(clip, t, unreal.AnimPoseEvaluationOptions()), "root", unreal.AnimPoseSpaces.WORLD).translation for t in (0, clip.get_play_length())]
        return (ends[1] - ends[0]).length()
    unreal.EditorAssetLibrary.make_directory(TARGET)
    began, made = time.monotonic(), 0

    def retarget(paths):
        batch = unreal.IKRetargetBatchOperationInputs()
        for key, value in dict(assets_to_retarget=[registry.get_asset_by_object_path(f"{p}.{p.rsplit('/', 1)[1]}") for p in paths],
                               source_mesh=source, target_mesh=target, ik_retarget_asset=rig, target_path=TARGET, search="M_Neutral_", replace="",
                               include_referenced_assets=False, overwrite_existing_files=True).items():
            batch.set_editor_property(key, value)
        for result in unreal.IKRetargetBatchOperation.run_batch_retarget_with_results(batch):
            if result.get_editor_property("status") != unreal.IKRetargetBatchAssetStatus.RETARGETED:
                raise RuntimeError(f"{result.get_editor_property('source_asset').asset_name}: {result.get_editor_property('reason')}")
            yield result.get_editor_property("source_asset").get_asset(), result.get_editor_property("retargeted_asset").get_asset()
    keep_way(False)
    for was, now in [(way(a), way(b)) for a, b in retarget([next(p for p in todo if p.endswith("Run_Loop_F"))])]:
        share = was / now  # measured on one clip, used for all
    ground, jumps = [p for p in todo if "_Jump_" not in p], [p for p in todo if "_Jump_" in p]
    for part in [some[i:i + 24] for some in (ground, jumps) for i in range(0, len(some), 24)]:
        keep_way("_Jump_" in part[0])  # only a jump goes up and down. It leaves the hips 3 cm lower, which no eye finds in the air
        for before, clip in retarget(part):
            was, now = way(before), way(clip)
            if abs(was - now) > 1 + 0.001 * was:
                raise RuntimeError(f"{clip.get_name()} covers {now:.0f} cm instead of {was:.0f}")
            if "_Loop" in clip.get_name() and "Fall" not in clip.get_name() and seam(clip) > seam(before) + 2:
                raise RuntimeError(f"{clip.get_name()}: the hands are {seam(clip):.0f} cm away from where they began after one time round")
            library = unreal.AnimationLibrary
            for track in library.get_animation_notify_track_names(clip):
                library.remove_animation_notify_track(clip, track)
            library.remove_all_curve_data(clip)
            clip.set_editor_property("curve_compression_settings", unreal.load_asset("/Engine/Animation/DefaultAnimCurveCompressionSettings"))
            clip.set_editor_property("enable_root_motion", True)  # only so the index can read where the clip goes. The game never moves by it
            clip.set_editor_property("force_root_lock", False)
            if not unreal.EditorAssetLibrary.save_loaded_asset(clip, False):
                raise RuntimeError("Could not save " + clip.get_name())
            made += 1
        unreal.log(f"MOTION {made} of {len(todo)} clips after {time.monotonic() - began:.0f} s")
        unreal.SystemLibrary.collect_garbage()
    unreal.log(f"MOTION IMPORT OK {made}")


def sample_project(root):
    where = os.environ.get("CALYX_MOTION_SAMPLE")
    note = root / "cache/motion-sample.txt"
    if not where and note.is_file():
        where = note.read_text(encoding="utf-8-sig").strip().strip('"')
    if not where:
        raise SystemExit(f"Say where the Game Animation Sample project is: set CALYX_MOTION_SAMPLE, or write the folder into {note}.\n"
                         "The game plays without it, with its older movement.")
    found = Path(where)
    if not (found / "Content/Characters/UEFN_Mannequin/Animations/Run").is_dir():
        raise SystemExit(f"{found} is not the Game Animation Sample: it has no Content/Characters/UEFN_Mannequin/Animations/Run.")
    return found


def outside(few, only_index):
    import shutil
    import subprocess
    from local_runtime import BASE, CACHE, QUIET, ROOT, SHADOW, editor_script
    from run_slots import Job, Turn
    here, project = ROOT / "Calyx/Content/Hunt/LocalMotion", CACHE / "motion-import"
    if not only_index:
        sample = sample_project(ROOT) / "Content"
        content = project / "Content"

        def copy(a, b):
            if not b.is_file() or b.stat().st_size != a.stat().st_size or b.stat().st_mtime_ns != a.stat().st_mtime_ns:
                b.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(a, b)
        for part in ("Characters/UEFN_Mannequin/Meshes", "Characters/UEFN_Mannequin/Rigs", "Characters/UE5_Mannequins/Meshes", "Characters/UE5_Mannequins/Rigs"):
            for file in (sample / part).glob("*.uasset"):
                copy(file, content / part / file.name)
        for file in (ROOT / "Calyx/Content/Characters/Mannequins/Meshes").glob("*.uasset"):
            copy(file, content / "Characters/Mannequins/Meshes" / file.name)
        todo = []
        for folder in FOLDERS:
            part = f"Characters/UEFN_Mannequin/Animations/{folder}"
            for file in sorted((sample / part).glob("M_Neutral_*.uasset")):
                if (FEW.fullmatch(file.stem) if few else WANTED.match(file.stem) and not UNWANTED.search(file.stem)):
                    copy(file, content / part / file.name)
                    todo.append(f"/Game/{part}/{file.stem}")
        print(f"{len(todo)} clips to retarget", flush=True)
        plugins = ["PythonScriptPlugin", "EditorScriptingUtilities", "IKRig", "ControlRig", "FullBodyIK", "ACLPlugin", "PoseSearch", "TextureFormatOodle", "AnimationData"]
        (project / "MotionImport.uproject").write_text(json.dumps({
            "FileVersion": 3, "EngineAssociation": "5.9", "Description": "Scratch project of scripts/motion_import.py", "DisableEnginePluginsByDefault": True,
            "Plugins": [{"Name": n, "Enabled": True} for n in plugins]}, indent=1), encoding="utf-8")
        (project / "clips.json").write_text(json.dumps(todo), encoding="utf-8")
        log = project / "import.log"
        with Turn("motion_import.py", alone=True):
            shutil.rmtree(content / "Hunt", ignore_errors=True)
            job = Job()
            child = subprocess.Popen([str(SHADOW / "UnrealEditor-Cmd.exe"), str(project / "MotionImport.uproject"), "-run=pythonscript",
                                      "-script=" + str(Path(__file__).resolve()), "-nullrhi", *QUIET, "-nosound", "-abslog=" + str(log)], cwd=BASE,
                                     env=dict(os.environ, CALYX_MOTION_LIST=str(project / "clips.json"), **{"UE-LocalDataCachePath": str(CACHE / "ddc")}),
                                     stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, creationflags=subprocess.CREATE_NO_WINDOW)
            job.add(child)
            code = child.wait()
            lines = log.read_text(encoding="utf-8", errors="replace").splitlines() if log.is_file() else []
            if not any("MOTION IMPORT OK" in line for line in lines):
                print("\n".join([line for line in lines if "Error" in line or "LogPython" in line][-25:]))
                raise SystemExit(f"The retarget failed with exit code {code}. See {log}")
            print(next(line for line in reversed(lines) if "MOTION IMPORT OK" in line))
            clips = here / "Clips"
            shutil.rmtree(clips, ignore_errors=True)
            shutil.copytree(content / "Hunt/LocalMotion/Clips", clips)
    editor_script("motion_index.py")


if __name__ == "__main__" and unreal is None:
    import argparse
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--few", action="store_true")
    parser.add_argument("--index", action="store_true")
    chosen = parser.parse_args()
    outside(chosen.few, chosen.index)
elif unreal is not None and os.environ.get("CALYX_MOTION_LIST"):
    inside()
