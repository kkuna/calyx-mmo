"""Bring the recorded slide and hurdle of Epic's Game Animation Sample to the Seeker.

    python scripts/move_import.py

Needs the sample and the built editor, as scripts/motion_import.py does, and uses its retargeting. The handful of clips below goes to
Content/Hunt/LocalMotion/Moves, which Git ignores. Without them the slide and the vault keep the poses made in CalyxTraversalPose.cpp.
Prints where the hips, hands and feet are in the first second and a half of each clip, which is where the times in that file come from. See design/traversal-moves.md.
"""
from pathlib import Path
import json
import os

try:
    import unreal
except ImportError:
    unreal = None

NAME = "Moves"
ANIMATIONS = "Characters/UEFN_Mannequin/Animations"
MEASURE = f"{ANIMATIONS}/Run/M_Neutral_Run_Loop_F"  # motion_import.py takes her size from it. It is not kept
CLIPS = [
    f"{ANIMATIONS}/Slide/M_Neutral_Slide_FootOut_Into_Lfoot",
    f"{ANIMATIONS}/Slide/M_Neutral_Slide_FootOut_Loop",
    f"{ANIMATIONS}/Slide/M_Neutral_Slide_FootOut_Out_Moving_Run",
    f"{ANIMATIONS}/Traversal/Hurdle/M_Neutral_Traversal_Hurdle_1_0_run_F_Lfoot",
]


def inside():
    import sys
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import motion_import
    os.environ["CALYX_MOTION_LIST"] = os.environ["CALYX_MOVE_LIST"]  # only now, or the import above would start its own work
    motion_import.TARGET = f"/Game/Hunt/LocalMotion/{NAME}"
    motion_import.inside()
    poses = unreal.AnimPoseExtensions
    for path in CLIPS:
        name = path.rsplit("/", 1)[1].replace("M_Neutral_", "")
        clip = unreal.load_asset(f"{motion_import.TARGET}/{name}")
        long = clip.get_play_length()
        unreal.log(f"MOVE {name} {long:.2f} s")
        for i in range(int(min(long, 1.5) * 20) + 1):
            pose = poses.get_anim_pose_at_time(clip, i / 20, unreal.AnimPoseEvaluationOptions())
            at = [poses.get_bone_pose(pose, bone, unreal.AnimPoseSpaces.WORLD).translation for bone in ("root", "pelvis", "hand_l", "hand_r", "foot_l", "foot_r")]
            unreal.log(f"MOVE   {i / 20:.2f} " + " ".join(f"{b}({p.x:.0f},{p.y:.0f},{p.z:.0f})" for b, p in zip(("root", "hips", "lhand", "rhand", "lfoot", "rfoot"), at)))


def outside():
    import shutil
    import subprocess
    import motion_import
    from local_runtime import BASE, CACHE, QUIET, ROOT, SHADOW
    from run_slots import Job, Turn
    sample, project = motion_import.sample_project(ROOT) / "Content", CACHE / "move-import"
    content = project / "Content"
    with Turn("move_import.py", alone=True):
        shutil.rmtree(content, ignore_errors=True)
        for part in ("Characters/UEFN_Mannequin/Meshes", "Characters/UEFN_Mannequin/Rigs", "Characters/UE5_Mannequins/Meshes", "Characters/UE5_Mannequins/Rigs"):
            shutil.copytree(sample / part, content / part, ignore=lambda folder, names: [n for n in names if not n.endswith(".uasset")])
        shutil.copytree(ROOT / "Calyx/Content/Characters/Mannequins/Meshes", content / "Characters/Mannequins/Meshes")
        for clip in [MEASURE, *CLIPS]:
            (content / clip).parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(sample / f"{clip}.uasset", content / f"{clip}.uasset")
        plugins = ["PythonScriptPlugin", "EditorScriptingUtilities", "IKRig", "ControlRig", "FullBodyIK", "ACLPlugin", "PoseSearch", "TextureFormatOodle", "AnimationData"]
        (project / "MoveImport.uproject").write_text(json.dumps({
            "FileVersion": 3, "EngineAssociation": "5.9", "Description": "Scratch project of scripts/move_import.py", "DisableEnginePluginsByDefault": True,
            "Plugins": [{"Name": n, "Enabled": True} for n in plugins]}, indent=1), encoding="utf-8")
        (project / "clips.json").write_text(json.dumps([f"/Game/{c}" for c in [MEASURE, *CLIPS]]), encoding="utf-8")
        log, job = project / "import.log", Job()
        child = subprocess.Popen([str(SHADOW / "UnrealEditor-Cmd.exe"), str(project / "MoveImport.uproject"), "-run=pythonscript",
                                  "-script=" + str(Path(__file__).resolve()), "-nullrhi", *QUIET, "-nosound", "-abslog=" + str(log)], cwd=BASE,
                                 env=dict(os.environ, CALYX_MOVE_LIST=str(project / "clips.json"), **{"UE-LocalDataCachePath": str(CACHE / "ddc")}),
                                 stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, creationflags=subprocess.CREATE_NO_WINDOW)
        job.add(child)
        code = child.wait()
        lines = log.read_text(encoding="utf-8", errors="replace").splitlines() if log.is_file() else []
        if not any("MOTION IMPORT OK" in line for line in lines):
            print("\n".join([line for line in lines if "Error" in line or "LogPython" in line][-25:]))
            raise SystemExit(f"The retarget failed with exit code {code}. See {log}")
        print("\n".join(line.split("LogPython: ", 1)[1] for line in lines if "LogPython: MOVE" in line))
        made, here = content / f"Hunt/LocalMotion/{NAME}", ROOT / f"Calyx/Content/Hunt/LocalMotion/{NAME}"
        shutil.rmtree(here, ignore_errors=True)
        here.mkdir(parents=True)
        for clip in CLIPS:
            name = clip.rsplit("/", 1)[1].replace("M_Neutral_", "") + ".uasset"
            shutil.copy2(made / name, here / name)
    print(len(CLIPS), "clips in", here)


if unreal is None and __name__ == "__main__":
    outside()
elif unreal is not None and os.environ.get("CALYX_MOVE_LIST"):
    inside()
