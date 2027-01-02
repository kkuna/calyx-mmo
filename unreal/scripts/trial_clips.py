"""Bring recorded clips on trial: retarget them to the Seeker's mannequin and keep them outside the game.

    python scripts/trial_clips.py list           every clip of every pack below, with its length and its bones, to cache/spear-trial/clips.json
    python scripts/trial_clips.py grips          how each pack holds its weapon, to cache/spear-trial/grips.json
    python scripts/trial_clips.py Mega Terra     retarget the clips named for those sets, and measure the weapon in the hand and the way the clip goes

For choosing by eye, before anything is built into the game. The clips land in cache/spear-trial/Retarget/Plugins/SpearTrial/Content, a content
plugin of a scratch project. No cook and no package ever sees them. Only a film run mounts that folder (scripts/trial_film.py).

Nothing is corrected: no mirroring, no limit to hips or back, no other speed. What a clip looks like here is what was recorded.
The packs come from Fab, with the editor's Fab window, into cache/fab-inspect. See art/README.md, "Clips on trial".
"""
from pathlib import Path
import json
import math
import os
import re

try:
    import unreal
except ImportError:
    unreal = None

MANNY = "/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple"
# use: the clips worth a look. folder: below Content. clips and meshes: below that. mesh: the one the clips were made for. weapon: how to find the recorded weapon, either two
# bones (foot, tip), or a bone and the axis of it that runs to the point. shield: its bone, and the axes of it that run out of the face and to the top.
# Without one the back of her left hand is the face, as in the game.
SETS = {
    "Mega": dict(folder="SpearAnimationsV2", clips="Animations/Character", meshes="Mannequin/Character/Mesh", mesh="SK_Mannequin", weapon=dict(bone="ik_hand_gun", axis=(0, 0, 1)),
                use=r"A_1H_Idle_0[1234]|A_1H_0[234]_\w+|A_1H_Throw|A_1H_Crouch_02"),
    "Dogun": dict(folder="SwordAndShield_AnimSample_Free", clips="Animations/RootMotion", meshes="Demo/Meshes", mesh="SKM_Manny_Simple", weapon=dict(bone="hand_r", axis=(-0.182, -0.085, 0.98)),
                 use=r"AS_SWS_(Combo_0[12]|Skill_\w+|Guard_Loop|Idle_Combat|Hit_Light_F)_RM"),
    "Terra": dict(folder="ParagonTerra/Characters/Heroes/Terra", clips="Animations", meshes="Meshes", mesh="Terra", weapon=dict(bone="weapon_slide", axis=(0, 1, 0)), shield=("weapon_l", (1, 0, 0), (0, 0, 1)),
                 use="Idle|Primary_Melee_[A-D]_slow(_Recovery)?|Primary_Melee_Air|RMB_(intro|end|Shield_pose|melee|melee_recovery|HitReact)|E_ability|Q_swing_B|R_Intro|R_ending|Cast"),
    "Greystone": dict(folder="ParagonGreystone/Characters/Heroes/Greystone", clips="Animations", meshes="Meshes", mesh="Greystone", weapon=dict(foot="sword_bottom", tip="sword_top"), shield=("shield_outer", (0, 0, 1), (0, 1, 0)),
                     use="Idle|Attack_Primary[ABC]|Attack_[A-D]_Slow(_Recovery)?|Attack_[BC]_Med|Attack_RMB|Ability_[EQR]|Deflect_InPlace|Jump_Melee|Cast"),
    "Steel": dict(folder="ParagonSteel/Characters/Heroes/Steel", clips="Animations", meshes="Meshes", mesh="Steel", weapon=dict(bone="hand_r", axis=(0, 0, 1)), shield=("loarm_shield_back_l", (0, 0, 1), (0, 1, 0)),
                 use=r"Steel_(Ability_(Bash|Block_Idle|CowCatcher_(Start|Charge|End|Deploy)|GroundSm\w+|Shield(Block)?_Deploy|Shield_Idle(_Overhead)?|Shield_Transition_Overhead|ShieldDive(_Recover)?|Ultimate_Intro)|Attack_Melee_[A-D]_(Normal_)?V1(_Recovery)?|Attack_GuardBreak_A|Attack_Melee_Charge_[AC]|Idle_Combat)"),
}


def listing():
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    registry.scan_paths_synchronous(["/Game"], True)
    out = {}
    for name, kit in SETS.items():
        rows, bones = [], {}
        for a in registry.get_assets_by_path("/Game/" + kit["folder"], True):
            kind, path = str(a.asset_class_path.asset_name), str(a.package_name)
            if kind == "AnimSequence":
                s = a.get_asset()
                notes = [[str(e.get_editor_property("notify_name")), round(unreal.AnimationLibrary.get_anim_notify_event_trigger_time(e), 3)] for e in unreal.AnimationLibrary.get_animation_notify_events(s)]
                rows.append([path, round(s.get_play_length(), 3), str(s.get_editor_property("additive_anim_type")).split(".")[-1].split(":")[0], notes])
            elif kind == "SkeletalMesh":
                try:
                    tool = unreal.SkeletonModifier()
                    tool.set_skeletal_mesh(a.get_asset())
                    bones[path] = [(str(b), str(tool.get_parent_name(b))) for b in tool.get_all_bone_names()]
                except Exception as e:  # noqa: BLE001  a list with a gap is still a list
                    bones[path] = str(e)
        out[name] = dict(clips=rows, bones=bones)
        unreal.log(f"TRIAL {name}: {len(rows)} clips, {len(bones)} meshes")
    Path(os.environ["CALYX_TRIAL_OUT"]).write_text(json.dumps(out), encoding="utf-8")
    unreal.log("TRIAL OK")


def grips():
    """How each pack holds its weapon: the sockets of its mesh, and the weapon bones seen from the right hand in one picture of an idle clip."""
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    registry.scan_paths_synchronous(["/Game"], True)
    known, out = json.loads(Path(os.environ["CALYX_TRIAL_OUT"]).with_name("clips.json").read_text(encoding="utf-8")), {}
    for name, kit in SETS.items():
        mesh = unreal.load_asset(f"/Game/{kit['folder']}/{kit['meshes']}/{kit['mesh']}")
        sockets = [mesh.get_socket_by_index(i) for i in range(mesh.num_sockets())]
        row = dict(sockets=[[str(s.get_editor_property(k)) for k in ("socket_name", "bone_name", "relative_location", "relative_rotation")] for s in sockets], bones={})
        clip = unreal.load_asset(next(c[0] for c in known[name]["clips"] if "idle" in c[0].lower() and "/" + kit["clips"] + "/" in c[0]))
        options = unreal.AnimPoseEvaluationOptions()
        options.set_editor_property("optional_skeletal_mesh", mesh)
        pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(clip, 0.0, options)
        for bone in ("weapon_r", "weapon_slide", "sword_bottom", "sword_top", "ik_hand_gun", "index_01_r", "thumb_01_r", "weapon_l", "shield_inner", "shield_outer"):
            if bone in [str(b) for b in unreal.AnimPoseExtensions.get_bone_names(pose)]:
                hand = "hand_l" if bone in ("weapon_l", "shield_inner", "shield_outer") else "hand_r"
                t = unreal.AnimPoseExtensions.get_bone_pose(pose, bone, unreal.AnimPoseSpaces.WORLD).make_relative(unreal.AnimPoseExtensions.get_bone_pose(pose, hand, unreal.AnimPoseSpaces.WORLD))
                axes = {k: [round(v, 2) for v in t.rotation.rotate_vector(unreal.Vector(*a)).to_tuple()] for k, a in dict(x=(1, 0, 0), y=(0, 1, 0), z=(0, 0, 1)).items()}
                row["bones"][bone] = dict(at=[round(v, 1) for v in t.translation.to_tuple()], **axes)
        out[name] = row
    Path(os.environ["CALYX_TRIAL_OUT"]).write_text(json.dumps(out, indent=1), encoding="utf-8")
    unreal.log("TRIAL OK")


SEGMENTS = [("upperarm_l", "lowerarm_l"), ("lowerarm_l", "hand_l"), ("upperarm_r", "lowerarm_r"), ("lowerarm_r", "hand_r"), ("thigh_l", "calf_l"), ("calf_l", "foot_l"),
            ("thigh_r", "calf_r"), ("calf_r", "foot_r"), ("pelvis", "neck_01"), ("neck_01", "head")]
SEEN = ("root", "pelvis", "spine_05", "head", "hand_l", "hand_r", "lowerarm_l", "ball_l", "ball_r")


def retarget():
    """In the scratch project: retarget, compare every limb with the recorded one, and note the weapon and the way for each sixtieth of a second."""
    for name in os.environ["CALYX_TRIAL_SET"].split(","):
        retarget_set(name)
    unreal.log("TRIAL OK")


def retarget_set(name):
    facts = retarget_clips(SETS[name], name, "/SpearTrial/" + name)
    (Path(os.environ["CALYX_TRIAL_OUT"]) / f"{name}.json").write_text(json.dumps(facts), encoding="utf-8")


def retarget_clips(kit, name, target_path):
    """Nothing but a retarget, and what there is to know about each clip. Also what scripts/kit_import.py uses for a kit that plays as it was recorded."""
    maths, poses = unreal.MathLibrary, unreal.AnimPoseExtensions
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    registry.scan_paths_synchronous(["/Game", "/" + target_path.split("/")[1]], True)
    source, target = unreal.load_asset(f"/Game/{kit['folder']}/{kit['meshes']}/{kit['mesh']}"), unreal.load_asset(MANNY)
    if not (source and target):
        raise RuntimeError("The meshes did not load")
    library, tools, rigs = unreal.EditorAssetLibrary, unreal.AssetToolsHelpers.get_asset_tools(), f"/Game/Rigs/{name}"
    for path in (rigs, target_path):
        if library.does_directory_exist(path):
            library.delete_directory(path)
    ours = tools.create_asset("IK_Source", rigs, unreal.IKRigDefinition, unreal.IKRigDefinitionFactory())
    theirs = tools.create_asset("IK_Target", rigs, unreal.IKRigDefinition, unreal.IKRigDefinitionFactory())
    rig = tools.create_asset("RTG", rigs, unreal.IKRetargeter, unreal.IKRetargetFactory())
    unreal.IKRetargetBatchOperation.auto_generate_retarget_assets(source, target, ours, theirs, rig)
    controller = unreal.IKRetargeterController.get_controller(rig)
    for op in (controller.get_op_controller(i) for i in range(controller.get_num_retarget_ops())):
        if isinstance(op, unreal.IKRetargetRunIKRigController):  # the arms take their angles from the actor. A goal would pull them towards where his hands were
            settings = op.get_settings()
            limbs = [limb.copy() for limb in settings.get_editor_property("chains")]
            for limb in limbs:
                limb.set_editor_property("enable_ik", str(limb.get_editor_property("target_chain_name")).endswith("Leg"))
            settings.set_editor_property("chains", limbs)
            op.set_settings(settings)
    found = {str(a.asset_name): a for a in registry.get_assets_by_path(f"/Game/{kit['folder']}/{kit['clips']}", True) if str(a.asset_class_path.asset_name) == "AnimSequence"}
    wanted = sorted(n for n in found if re.fullmatch(kit["use"], n))
    batch = unreal.IKRetargetBatchOperationInputs()
    for key, value in dict(assets_to_retarget=[found[w] for w in wanted], source_mesh=source, target_mesh=target, ik_retarget_asset=rig, target_path=target_path,
                           include_referenced_assets=False, overwrite_existing_files=True).items():
        batch.set_editor_property(key, value)
    facts, worst = {}, {}
    for result in unreal.IKRetargetBatchOperation.run_batch_retarget_with_results(batch):
        before = result.get_editor_property("source_asset")
        if result.get_editor_property("status") != unreal.IKRetargetBatchAssetStatus.RETARGETED:
            raise RuntimeError(f"{before.asset_name}: {result.get_editor_property('reason')}")
        was, clip = before.get_asset(), result.get_editor_property("retargeted_asset").get_asset()
        for track in unreal.AnimationLibrary.get_animation_notify_track_names(clip):
            unreal.AnimationLibrary.remove_animation_notify_track(clip, track)
        unreal.AnimationLibrary.remove_all_curve_data(clip)
        clip.set_editor_property("curve_compression_settings", unreal.load_asset("/Engine/Animation/DefaultAnimCurveCompressionSettings"))
        if not library.save_loaded_asset(clip, False):
            raise RuntimeError("Could not save " + clip.get_name())
        options = [unreal.AnimPoseEvaluationOptions() for _ in range(2)]
        options[0].set_editor_property("optional_skeletal_mesh", source)
        options[1].set_editor_property("optional_skeletal_mesh", target)
        rows, grip, plate, off = {b: [] for b in (*SEEN, "point")}, [], [], {}
        for n in range(int(was.get_play_length() * 60) + 1):
            a, b = (poses.get_anim_pose_at_time(c, min(n / 60, was.get_play_length() - 1e-3), o) for c, o in zip((was, clip), options))

            def at(pose, bone):
                return poses.get_bone_pose(pose, bone, unreal.AnimPoseSpaces.WORLD)
            for p, q in SEGMENTS:
                ways = [(at(x, q).translation - at(x, p).translation).normal() for x in (a, b)]
                off.setdefault(p + ">" + q, []).append(math.degrees(math.acos(max(-1, min(1, ways[0].dot(ways[1]))))))
            arm = kit["weapon"]
            if "foot" in arm:
                blade = (at(a, arm["tip"]).translation - at(a, arm["foot"]).translation).normal()
            else:
                blade = at(a, arm["bone"]).rotation.rotate_vector(unreal.Vector(*arm["axis"])).normal()
            hand = at(b, "hand_r")
            blade = hand.rotation.inversed().rotate_vector(blade)
            grip.append([round(v, 5) for v in maths.make_rot_from_xz(blade, unreal.Vector(1, 0, 0)).quaternion().to_tuple()])
            if "shield" in kit:
                bone, face, top = kit["shield"]
                plate.append([round(v, 4) for axis in (face, top) for v in at(b, "hand_l").rotation.inversed().rotate_vector(at(a, bone).rotation.rotate_vector(unreal.Vector(*axis))).to_tuple()])
            fist = hand.transform_location(unreal.Vector(-8.5, 3, 0))
            for bone in SEEN:
                rows[bone].append([round(v, 2) for v in at(b, bone).translation.to_tuple()])
            rows["point"].append([round(v, 2) for v in (fist + hand.rotation.rotate_vector(blade) * 126.7).to_tuple()])
        mean = {k: round(sum(v) / len(v), 1) for k, v in off.items()}
        worst[clip.get_name()] = max(mean.values())
        facts[clip.get_name()] = dict(length=was.get_play_length(), grip=grip, plate=plate, tracks=rows, apart=mean)
    for name2, angle in worst.items():
        unreal.log(f"TRIAL {name2}: {facts[name2]['length']:.2f} s, limbs within {angle} degrees of the recorded ones on average, goes {math.dist(facts[name2]['tracks']['root'][0], facts[name2]['tracks']['root'][-1]):.0f} cm")
    return facts



def scratch(step, name):
    """Copy what the step needs into the scratch project, and run it there."""
    import shutil
    import subprocess
    from local_runtime import BASE, CACHE, QUIET, ROOT, SHADOW
    from run_slots import Job, Turn
    project, packs = CACHE / "spear-trial/Retarget", CACHE / "fab-inspect/Content"
    content, plugin = project / "Content", project / "Plugins/SpearTrial"

    def copy(a, b):
        if not b.is_file() or b.stat().st_size != a.stat().st_size:
            b.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(a, b)
    (plugin / "Content").mkdir(parents=True, exist_ok=True)
    for kit in SETS.values():
        for part in (kit["clips"], kit["meshes"]):  # animations and the skeleton they need. Nothing that runs, and no maps
            for file in (packs / kit["folder"] / part).rglob("*.uasset"):
                copy(file, content / kit["folder"] / file.relative_to(packs / kit["folder"]))
    for file in (ROOT / "Calyx/Content/Characters/Mannequins/Meshes").glob("*.uasset"):
        copy(file, content / "Characters/Mannequins/Meshes" / file.name)
    (plugin / "SpearTrial.uplugin").write_text(json.dumps({"FileVersion": 3, "Version": 1, "FriendlyName": "SpearTrial", "CanContainContent": True}), encoding="utf-8")
    (project / "SpearRetarget.uproject").write_text(json.dumps({
        "FileVersion": 3, "EngineAssociation": "5.9", "Description": "Scratch project of scripts/trial_clips.py", "DisableEnginePluginsByDefault": True,
        "Plugins": [{"Name": n, "Enabled": True} for n in ("PythonScriptPlugin", "EditorScriptingUtilities", "IKRig", "ControlRig", "FullBodyIK", "ACLPlugin",
                                                          "TextureFormatOodle", "AnimationData", "SpearTrial")]}, indent=1), encoding="utf-8")
    log, out = project / f"{step}-{name}.log", CACHE / "spear-trial" / ({"list": "clips.json", "grips": "grips.json"}.get(step, ""))
    with Turn("trial_clips.py", alone=True):
        job = Job()
        child = subprocess.Popen([str(SHADOW / "UnrealEditor-Cmd.exe"), str(project / "SpearRetarget.uproject"), "-run=pythonscript",
                                  "-script=" + str(Path(__file__).resolve()), "-nullrhi", *QUIET, "-nosound", "-abslog=" + str(log)], cwd=BASE,
                                 env=dict(os.environ, CALYX_TRIAL_STEP=step, CALYX_TRIAL_SET=name, CALYX_TRIAL_OUT=str(out),
                                          **{"UE-LocalDataCachePath": str(CACHE / "ddc")}),
                                 stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, creationflags=subprocess.CREATE_NO_WINDOW)
        job.add(child)
        child.wait()
    lines = log.read_text(encoding="utf-8", errors="replace").splitlines() if log.is_file() else []
    print("\n".join(s[s.index("TRIAL"):] for s in lines if "TRIAL " in s))
    if not any("TRIAL OK" in s for s in lines):
        print("\n".join([s for s in lines if "Error" in s][-20:]))
        raise SystemExit(f"Failed. See {log}")


if unreal is not None and "CALYX_TRIAL_STEP" in os.environ:  # not when kit_import.py borrows from here
    dict(list=listing, grips=grips, retarget=retarget)[os.environ["CALYX_TRIAL_STEP"]]()
elif unreal is None and __name__ == "__main__":
    import argparse
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("set", nargs="+", choices=["list", "grips", *SETS])
    chosen = parser.parse_args().set
    scratch(chosen[0], "all") if chosen[0] in ("list", "grips") else scratch("retarget", ",".join(chosen))
