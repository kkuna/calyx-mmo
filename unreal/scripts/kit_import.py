"""Bring recorded fighting motion to the Seeker, one weapon at a time, from free animations on Fab.

    python scripts/kit_import.py Bow          retarget to Manny, copy into the game, write down which clip plays for which action
    python scripts/kit_import.py Bow --index  only the last step, after a change of the table below

Each kit has a listing of its own on Fab (named in KITS below). Add it to any Unreal project with the Fab window of the
editor, and say where that project's Content folder is in the variable CALYX_KITS or in the one-line file cache/kits.txt. Without either,
the script looks in cache/fab-inspect/Content. It only reads from there, and takes the animations and the skeleton they need. The
models, materials, effects and sounds stay where they are.

The clips are retargeted in a project of their own, cache/kit-import, and go to Content/Hunt/LocalKits/<weapon>, which Git ignores.
A weapon without its kit keeps its drawn poses. See design/battle-pose.md. The bow and the spear are in use. The other kits are retired.
"""
from pathlib import Path
import json
import math
import os
import re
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
# back: the clip for the second way of a blow that has two. mirror: left and right change places, for someone who holds it the other way round.
# of: the clip comes from the character of another kit. hips: the least and the greatest height of the hips in cm,
# for a clip that leaps or folds where she should not. Her feet stay where they were. upright: where the hips are
# lifted, the back straightens by this many degrees as well.
# points: for someone with empty hands. Our weapon is in the right one, and this says where its head looks: the second of the clip, degrees to
# the right, degrees up. Over 90 leans back over the shoulder.
# upper: her hips and legs keep the drawn stance. bend: her back leans forward by no more than about this many degrees.
# natural: the clips play as they were recorded, at their own speed, and no key stretches them. Of these, `begin` is the second of the clip at
# the press, `end` the one where its movement is over, and follow how much of the look up and down the blow goes along with. turn: the whole clip
# faces that many degrees further right. The import works it out, so that the point is on the line she aims along when the blow `lands`, and
# check_fight.py ArcSpear measures it in the game. blend: half of what she did before is gone after
# that many seconds. The slam has the longest way to go before it lands. steps: the clip steps forward, and the server's step carries it. clips and meshes are
# folders below `folder`, weapon is the bone of the recorded weapon and its axis to the point, as in trial_clips.py.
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
    # A spear in the right hand and nothing in the left, which suits a shield. Guard, Lunge, Taunt and Dome keep their drawn poses. The owner chose
    # these from film on 2 January 2027 (trial_film.py). The clips land within 0.03 s of the server's blows by themselves.
    "Spear": dict(
        listing="Mega Spear Animation Pack, https://www.fab.com/listings/a6f8de4a-b0a3-4b9b-8afc-bd6f1bf20bfa", natural=True,
        folder="SpearAnimationsV2", clips="Animations/Character", meshes="Mannequin/Character/Mesh", mesh="SK_Mannequin", weapon=dict(bone="ik_hand_gun", axis=(0, 0, 1)),
        moves=dict(
            Thrust1=dict(clip="A_1H_03_Jab_Mid", lands=0.20, begin=0, end=0.667, follow=0.6),
            Thrust2=dict(clip="A_1H_03_Jab_High", lands=0.20, begin=0, end=0.667, follow=0.6),
            Thrust3=dict(clip="A_1H_03_Thrust_Mid", lands=0.30, steps=True, begin=0, end=0.833, follow=0.6),
            Slam=dict(clip="A_1H_04_Stab_Down", lands=0.20, blend=0.045, begin=0, end=0.667),
        )),
    # ---- Retired on 2 January 2027: the owner played the kits below and liked none of them. They still import, for anyone who wants to look again.
    # Both hands on a long glaive. The shield moves (Lunge, Taunt, Dome and the guard) have no counterpart and keep their drawn poses.
    "FengMao": dict(
        listing="Paragon: Feng Mao, https://www.fab.com/listings/af344d79-eca6-4b6c-aae9-87c617a27ba1",
        folder="ParagonFengMao/Characters/Heroes/FengMao", mesh="FengMao_GDC", shaft=dict(foot="weapon_butt_03", tip="weapon_bladeA_05", edge="weapon_bladeE_01"),
        moves=dict(
            Thrust1=dict(clip="Primary_A", keys=[(0, 0.0), (1, 0.215), (2, 0.27), (3, 0.48), (4, 0.80)]),
            Thrust2=dict(clip="Primary_B", keys=[(0, 0.0), (0.5, 0.035), (1, 0.105), (2, 0.16), (3, 0.40), (4, 0.70)]),
            Thrust3=dict(clip="Primary_C", keys=[(0, 0.0), (0.65, 0.05), (1, 0.115), (2, 0.17), (3, 0.50), (4, 0.95)]),
            Slam=dict(clip="Ultimate", hips=(74, 92), upright=20, keys=[(0, 0.72), (0.35, 0.85), (1, 0.955), (1.7, 1.12), (3, 1.18), (4, 1.20)]),
        )),
    # A great sword, its blade up the Z of the weapon bone and its leading edge along Y. His right hand is the upper one and hers is the left.
    "Maul": dict(
        listing="Paragon: Kwang, https://www.fab.com/listings/f4c67e92-b976-4b5b-ab9f-4c25b010f6f3",
        folder="ParagonKwang/Characters/Heroes/Kwang", mesh="Kwang_GDC", mirror=True, shaft=dict(bone="weapon_r", below=25, length=150),
        moves=dict(
            MaulSwing=dict(clip="PrimaryAttack_C_Slow", keys=[(0, 0.0), (0.7, 0.115), (1, 0.19), (2, 0.27), (3, 0.50), (4, 0.95)],
                           back=dict(clip="PrimaryAttack_B_Slow", keys=[(0, 0.03), (0.7, 0.12), (1, 0.195), (2, 0.27), (3, 0.50), (4, 0.95)])),
            MaulSmash=dict(of="FengMao", clip="Ultimate", hips=(74, 92), upright=20, keys=[(0, 0.80), (1, 0.955), (1.7, 1.11), (3, 1.18), (4, 1.20)]),
            Cleave=dict(clip="PrimaryAttack_A_Slow", keys=[(0, 0.04), (1, 0.197), (2, 0.27), (3, 0.47), (4, 0.90)],
                        back=dict(clip="PrimaryAttack_D_Slow", keys=[(0, 0.08), (1, 0.205), (2, 0.29), (3, 0.50), (4, 0.95)])),
            Leap=dict(of="FengMao", clip="Ultimate", hips=(74, 92), upright=20, keys=[(0, 0.45), (0.7, 0.84), (1, 0.99), (1.7, 1.11), (3, 1.18), (4, 1.20)]),
        )),
    # He throws with bare hands. Overload Beam is held too long for any of his clips and keeps its drawn pose.
    "Pulse": dict(
        listing="Paragon: Gideon, https://www.fab.com/listings/51935254-f70f-400a-8ca5-91a3e1b83e3b",
        folder="ParagonGideon/Characters/Heroes/Gideon", mesh="Gideon", shaft=dict(held=70, length=160),
        moves=dict(
            PulseBolt=dict(clip="Primary_Attack_A_Medium", keys=[(0, 0.0), (0.6, 0.10), (1, 0.19), (2, 0.30), (3, 0.60), (4, 0.95)],
                           points=[(0, 0, 55), (0.09, 0, 62), (0.19, 0, 20), (0.33, 2, 24), (0.62, 8, 42), (0.95, 10, 38)],
                           back=dict(clip="Primary_Attack_C_Medium", keys=[(0, 0.03), (0.6, 0.11), (1, 0.19), (2, 0.30), (3, 0.60), (4, 0.95)],
                                     points=[(0, 5, 50), (0.10, 12, 58), (0.19, 0, 22), (0.33, -2, 28), (0.62, 6, 44), (0.95, 10, 38)])),
            PulseLob=dict(clip="portal_blast_medium", hips=(78, 96), upright=12, keys=[(0, 0.24), (1, 0.335), (2, 0.37), (3, 0.40), (4, 0.42)],
                          points=[(0.24, 0, 112), (0.28, 0, 95), (0.335, 0, 22), (0.42, -8, -8), (0.62, 0, 15)]),
            Blaze=dict(clip="Primary_Attack_C_Medium", keys=[(0, 0.10), (1, 0.19), (2, 0.30), (3, 0.55), (4, 0.95)]),
            Tether=dict(clip="Primary_Attack_A_Medium", keys=[(0, 0.09), (1, 0.19), (2, 0.30), (3, 0.55), (4, 0.95)]),
            Nova=dict(clip="Cosmic_Rift", hips=(84, 96), upright=18, keys=[(0, 0.44), (1, 0.66), (2, 0.72), (3, 0.90), (4, 1.10)],
                      points=[(0.44, 0, 95), (0.54, 0, 118), (0.60, 0, 70), (0.66, 0, -22), (0.74, 0, -4), (0.90, 0, 5), (1.10, 5, 30)]),
        )),
    # She floats, so her legs dangle and only her upper body is used (upper), and she leans further than anyone who stands (bend). Heal Beam is held and keeps its drawn pose.
    "Mender": dict(
        listing="Paragon: The Fey, https://www.fab.com/listings/9afbcde6-4a14-4018-95c3-2f3a2e1da858",
        folder="ParagonFey/Characters/Heroes/Fey", mesh="Fey_GDC", upper=True, bend=22, shaft=dict(held=78, length=150),
        moves=dict(
            MenderBolt=dict(clip="Ability_LMB_A_Medium", keys=[(0, 0.0), (0.6, 0.09), (1, 0.19), (2, 0.28), (3, 0.60), (4, 0.95)],
                            points=[(0, 0, 70), (0.09, 0, 80), (0.19, 0, 34), (0.33, -5, 40), (0.62, 5, 60), (0.95, 5, 65)],
                            back=dict(clip="Cast", keys=[(0, 0.03), (0.6, 0.11), (1, 0.20), (2, 0.28), (3, 0.60), (4, 0.90)],
                                      points=[(0, 20, 72), (0.11, 30, 58), (0.20, 0, 34), (0.33, -8, 44), (0.60, 0, 60), (0.90, 5, 66)])),
            Circle=dict(clip="Ability_RMB", keys=[(0, 0.08), (1, 0.25), (2, 0.31), (3, 0.38), (4, 0.46)],
                        points=[(0.08, 0, 50), (0.17, 0, 60), (0.25, 0, 86), (0.46, 0, 84)]),
            Purge=dict(clip="Cast", keys=[(0, 0.08), (1, 0.21), (2, 0.30), (3, 0.50), (4, 0.75)],
                       points=[(0.08, 0, 60), (0.21, 0, 82), (0.33, 0, 88), (0.75, 0, 75)]),
            Mark=dict(clip="Ability_LMB_A_Medium", keys=[(0, 0.17), (1, 0.24), (2, 0.31), (3, 0.55), (4, 0.95)]),
            Beacon=dict(clip="Ability_RMB", keys=[(0, 0.08), (1, 0.27), (2, 0.36), (3, 0.44), (4, 0.50)]),
        )),
}


def rows_of(kit):
    """Every clip of the kit with its action, and whether it is the way back."""
    return [(action, m, back) for action, whole in kit["moves"].items() for m, back in ((whole, False), (whole.get("back"), True)) if m]


def reworked(clip, mesh, mirror, hips, upright, bend=0):
    """Left and right change places in a clip for the mannequin, whose bones stand the same on both sides at rest.
    The hips stay between two heights, and the legs follow. Gives back how far the hands rose in each picture."""
    poses, space = unreal.AnimPoseExtensions, unreal.AnimPoseSpaces
    options = unreal.AnimPoseEvaluationOptions()
    options.set_editor_property("optional_skeletal_mesh", mesh)
    count = unreal.AnimationLibrary.get_num_keys(clip)
    shots = [poses.get_anim_pose_at_frame(clip, n, options) for n in range(count)]
    names = [str(n) for n in poses.get_bone_names(shots[0])]
    swap = {"_l": "_r", "_r": "_l"} if mirror else {}
    other = {n: n[:-2] + swap[n[-2:]] if n[-2:] in swap and n[:-2] + swap[n[-2:]] in names else n for n in names}
    rest = {n: poses.get_ref_bone_pose(shots[0], n, space.WORLD) for n in names}

    def flip(q):
        return unreal.Quat(q.x, -q.y, -q.z, q.w) if mirror else q

    def place(v, up):
        return unreal.Vector(-v.x if mirror else v.x, v.y, v.z + up)

    def between(a, b):
        return unreal.MathLibrary.quat_find_between_vectors(a, b)
    low, high = hips or (-1e9, 1e9)
    lifts = [min(max(z, low), high) - z for z in (poses.get_bone_pose(shot, "pelvis", space.WORLD).translation.z for shot in shots)]
    parent = {n: next((str(b) for b in unreal.AnimationLibrary.find_bone_path_to_root(clip, n) if str(b) != n and str(b) in names), None) for n in names}
    keys = {n: ([], [], []) for n in names}
    leg = {} # the part of a leg that carries each bone
    for n in names:
        leg[n] = n if n[:-2] in ("thigh", "calf", "foot", "ik_foot") else leg.get(parent[n])
    trunk = {} # everything above the hips
    for n in names:
        trunk[n] = n == "spine_01" or trunk.get(parent[n], False)
    wanted, rises = [], []
    for shot, lift in zip(shots, lifts):
        world, put_at, back = {n: poses.get_bone_pose(shot, n, space.WORLD) for n in names}, {}, 0
        if lift > 0 and upright: # all of it by the time the hips are 15 cm up
            back = upright * min(lift / 15, 1)
        elif bend:
            spine = world["neck_01"].translation - world["pelvis"].translation
            leans = math.degrees(math.atan2(spine.y, spine.z))
            back = leans - bend * math.tanh(leans / bend) if leans > 0 else 0
        for n in names: # parents come first
            from_, at = world[other[n]], rest[n]
            turn = unreal.MathLibrary.multiply_quat_quat(flip(unreal.MathLibrary.multiply_quat_quat(from_.rotation, rest[other[n]].rotation.inversed())), at.rotation)
            put = unreal.Transform()
            put.translation, part = place(from_.translation, lift if parent[n] else 0), leg[n]
            if back and trunk[n]:
                lean = unreal.MathLibrary.quat_make_from_euler(unreal.Vector(-back, 0, 0))
                base = place(world[other["spine_01"]].translation, lift)
                put.translation = base + lean.rotate_vector(put.translation - base)
                turn = unreal.MathLibrary.multiply_quat_quat(lean, turn)
            if lift > 0 and part:
                was = place(from_.translation, 0)
                if "foot" in part:
                    put.translation = was
                else:
                    side = part[-2:]
                    hip, knee, foot = (place(world[other[b + side]].translation, 0) for b in ("thigh", "calf", "foot"))
                    top = hip + unreal.Vector(0, 0, lift)
                    a, b, way = (knee - hip).length(), (foot - knee).length(), foot - top
                    far = min(way.length(), (a + b) * 0.995)
                    way = way.normal()
                    out = (knee - hip) - way * (knee - hip).dot(way)
                    along = (a * a + far * far - b * b) / (2 * far)
                    bent = top + way * along + out.normal() * max(a * a - along * along, 0) ** 0.5
                    old, new, swing = (hip, top, between(knee - hip, bent - top)) if part.startswith("thigh") else (knee, bent, between(foot - knee, foot - bent))
                    put.translation = new + swing.rotate_vector(was - old)
                    turn = unreal.MathLibrary.multiply_quat_quat(swing, turn)
            put.rotation = turn.normalized()
            put.scale3d = from_.scale3d
            put_at[n] = put
            here = put.make_relative(put_at[parent[n]]) if parent[n] else put
            for key, value in zip(keys[n], (here.translation, here.rotation, here.scale3d)):
                key.append(value)
        wanted.append(put_at)
        rises.append(sum(put_at[h].translation.z - place(world[other[h]].translation, 0).z for h in ("hand_l", "hand_r")) / 2)
    controller = clip.get_editor_property("controller")
    for n in names:
        if not controller.set_bone_track_keys(n, *keys[n], False):
            controller.add_bone_curve(n, False)
            controller.set_bone_track_keys(n, *keys[n], False)
    for n in range(0, count, 5):
        now = poses.get_anim_pose_at_frame(clip, n, options)
        for bone in ("hand_l", "hand_r", "foot_l", "head"):
            off = (poses.get_bone_pose(now, bone, space.WORLD).translation - wanted[n][bone].translation).length()
            if off > 0.5:
                raise RuntimeError(f"{clip.get_name()}: {bone} is {off:.1f} cm from its place at frame {n}")
    return rises


def inside():
    """In the scratch project's editor: retarget, clean, measure where the recorded weapon sat in the hands, save."""
    weapon = os.environ["CALYX_KIT"]
    kit, target_path = KITS[weapon], TARGET.format(weapon)
    if kit.get("natural"):
        return as_recorded(kit, weapon, target_path)
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    registry.scan_paths_synchronous(["/Game"], True)
    target = unreal.load_asset(MANNY)
    library, tools, rigs = unreal.EditorAssetLibrary, unreal.AssetToolsHelpers.get_asset_tools(), f"/Game/Rigs/{weapon}"
    for path in (rigs, target_path):
        if library.does_directory_exist(path):
            library.delete_directory(path)
    moves_of = {}
    for _, m, _ in rows_of(kit):
        known = moves_of.setdefault(m.get("of", weapon), {})
        known[m["clip"]] = {**known.get(m["clip"], {}), **m}
    pairs, meshes = {}, {}
    for pack, moves in moves_of.items():
        kind, source_path = KITS[pack], "/Game/" + KITS[pack]["folder"]
        source = unreal.load_asset(f"{source_path}/Meshes/{kind['mesh']}")
        if not (source and target):
            raise RuntimeError("The meshes did not load")
        ours = tools.create_asset("IK_Source_" + pack, rigs, unreal.IKRigDefinition, unreal.IKRigDefinitionFactory())
        theirs = tools.create_asset("IK_Target_" + pack, rigs, unreal.IKRigDefinition, unreal.IKRigDefinitionFactory())
        retargeter = tools.create_asset("RTG_" + pack, rigs, unreal.IKRetargeter, unreal.IKRetargetFactory())
        unreal.IKRetargetBatchOperation.auto_generate_retarget_assets(source, target, ours, theirs, retargeter)
        wanted = sorted({*([kit[k] for k in ("load", "hold") if k in kit and pack == weapon]), *moves})
        found = {str(a.asset_name): a for a in registry.get_assets_by_path(source_path + "/Animations", True)}
        missing = [w for w in wanted if w not in found]
        if missing:
            raise RuntimeError("Not in the pack: " + ", ".join(missing))
        batch = unreal.IKRetargetBatchOperationInputs()
        for key, value in dict(assets_to_retarget=[found[w] for w in wanted], source_mesh=source, target_mesh=target, ik_retarget_asset=retargeter,
                               target_path=target_path, include_referenced_assets=False, overwrite_existing_files=True).items():
            batch.set_editor_property(key, value)
        for result in unreal.IKRetargetBatchOperation.run_batch_retarget_with_results(batch):
            before = result.get_editor_property("source_asset")
            if result.get_editor_property("status") != unreal.IKRetargetBatchAssetStatus.RETARGETED:
                raise RuntimeError(f"{before.asset_name}: {result.get_editor_property('reason')}")
            name = str(before.asset_name)
            pairs[name] = (before.get_asset(), result.get_editor_property("retargeted_asset").get_asset())
            meshes[name] = (source, target, pack)

    def bone(which, clip, second, name):
        options = unreal.AnimPoseEvaluationOptions()
        options.set_editor_property("optional_skeletal_mesh", meshes[clip][which])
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
    lifts = {}
    for name, (_, clip) in pairs.items():
        move = moves_of[meshes[name][2]].get(name, {})
        if kit.get("mirror") or kit.get("bend") or "hips" in move:
            lifts[name] = reworked(clip, target, kit.get("mirror", False), move.get("hips"), move.get("upright", 0), kit.get("bend", 0))
    if "shaft" in kit:
        # Where the recorded weapon points and where the hands are on it, sixty times a second.
        facts["shafts"], lengths = {}, {}
        for name, (before, _) in pairs.items():
            names = KITS[meshes[name][2]]["shaft"]
            rows = dict(turn=[], right=[], left=[], on_right=[], on_left=[])
            for n in range(int(before.get_play_length() * 60) + 1):
                at = n / 60
                if "held" in names:
                    from math import cos, radians, sin
                    keys = moves_of[meshes[name][2]][name]["points"]
                    after = next((n for n, k in enumerate(keys) if k[0] >= at), len(keys) - 1)
                    a, b = keys[max(after - 1, 0)], keys[after]
                    share = min(max((at - a[0]) / max(b[0] - a[0], 1e-3), 0), 1)
                    yaw, lift = (radians(a[k] + (b[k] - a[k]) * share * share * (3 - 2 * share)) for k in (1, 2))
                    blade = unreal.Vector(-sin(yaw) * cos(lift), cos(yaw) * cos(lift), sin(lift))
                    lead = unreal.Vector(-sin(yaw) * sin(lift), cos(yaw) * sin(lift), -cos(lift))
                    foot = unreal.Vector(0, 0, 0)
                    tip, edge = blade * names["length"], lead
                elif "bone" in names:
                    held = bone(0, name, at, names["bone"])
                    blade, lead = (held.rotation.rotate_vector(unreal.Vector(*v)) for v in ((0, 0, 1), (0, 1, 0)))
                    foot = held.translation - blade * names["below"]
                    tip, edge = foot + blade * names["length"], foot + lead
                else:
                    foot, tip, edge = (bone(0, name, at, names[k]).translation for k in ("foot", "tip", "edge"))
                up = (tip - foot).normal()
                side = (edge - foot) - up * (edge - foot).dot(up)
                if kit.get("mirror"):
                    up, side = (unreal.Vector(-v.x, v.y, v.z) for v in (up, side))
                if name in lifts: # lifted hands point it lower, so that the head still comes down to the ground
                    spot = at / before.get_play_length() * (len(lifts[name]) - 1)
                    near, next_ = (max(lifts[name][min(int(spot) + k, len(lifts[name]) - 1)], 0) for k in (0, 1))
                    up = (up - unreal.Vector(0, 0, (near + (next_ - near) * (spot % 1)) / 140)).normal()
                    side = side - up * side.dot(up)
                rows["turn"].append(list(unreal.MathLibrary.make_rot_from_xz(up, side * -1).quaternion().to_tuple()))
                along = (tip - foot).normal()
                for hand in ("right", "left"):
                    if "held" in names:
                        rows[hand].append(names["held"])
                        rows["on_" + hand].append(1 if hand == "right" else 0)
                        continue
                    out = bone(0, name, at, "hand_" + (hand[0] if not kit.get("mirror") else dict(right="l", left="r")[hand])).translation - foot
                    far = (out - along * out.dot(along)).length()
                    rows[hand].append(out.dot(along))
                    rows["on_" + hand].append(min(max((34 - far) / 14, 0), 1))
            for key in ("on_right", "on_left"): # a hand lets go and takes hold over a few pictures
                was = rows[key]
                rows[key] = [sum(was[max(n - 3, 0):n + 4]) / len(was[max(n - 3, 0):n + 4]) for n in range(len(was))]
            facts["shafts"][name], lengths[name] = rows, (tip - foot).length()
        facts["shaft_length"] = next(lengths[n] for n in lengths if meshes[n][2] == weapon)
        for name, rows in facts["shafts"].items(): # a borrowed weapon is as long as this one
            for hand in ("right", "left"):
                rows[hand] = [a * facts["shaft_length"] / lengths[name] for a in rows[hand]]
    for name, (_, clip) in pairs.items():
        for track in unreal.AnimationLibrary.get_animation_notify_track_names(clip):
            unreal.AnimationLibrary.remove_animation_notify_track(clip, track)
        unreal.AnimationLibrary.remove_all_curve_data(clip)
        clip.set_editor_property("curve_compression_settings", unreal.load_asset("/Engine/Animation/DefaultAnimCurveCompressionSettings"))
        if not library.save_loaded_asset(clip, False):
            raise RuntimeError("Could not save " + clip.get_name())
    Path(os.environ["CALYX_KIT_FACTS"]).write_text(json.dumps(facts, indent=1), encoding="utf-8")
    unreal.log(f"KIT IMPORT OK {len(pairs)}")


def as_recorded(kit, weapon, target_path):
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    from trial_clips import retarget_clips
    found = retarget_clips(dict(kit, use="|".join(re.escape(m["clip"]) for m in kit["moves"].values())), weapon, target_path)
    grips, aims = {}, {}
    for name, known in found.items():
        down = {}
        for foot in ("ball_l", "ball_r"):
            at = known["tracks"][foot]
            pace = [30 * math.dist(at[max(n - 1, 0)], at[min(n + 1, len(at) - 1)]) for n in range(len(at))]
            down[foot] = [p < 35 and a[2] < 5 for p, a in zip(pace, at)]
        m = next(m for m in kit["moves"].values() if m["clip"] == name)
        point, hips, root = (known["tracks"][b][round((m["begin"] + m["lands"]) * 60)] for b in ("point", "pelvis", "root"))
        aims[name] = dict(turn=math.degrees(math.atan2(point[0] - root[0], point[1] - root[1])), point=[a - b for a, b in zip(point, hips)])
        unreal.log(f"KIT {name}: turned {aims[name]['turn']:+.1f} degrees to the right")
        grips[name] = dict(turn=known["grip"], down_left=down["ball_l"], down_right=down["ball_r"])
    Path(os.environ["CALYX_KIT_FACTS"]).write_text(json.dumps(dict(load_at=[0.0] * 11, grips=grips, aims=aims)), encoding="utf-8")
    unreal.log(f"KIT IMPORT OK {len(found)}")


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
    used = [*([kit["load"]] if "load" in kit else []), *dict.fromkeys(m["clip"] for _, m, _ in rows_of(kit))]
    clips = [unreal.load_asset(f"{path}/Clips/{c}") for c in used]
    if not all(isinstance(c, unreal.AnimSequence) for c in clips):
        raise RuntimeError("A clip is missing. Run the whole import")
    moves = []
    for action, m, back in rows_of(kit):
        row = unreal.CalKitMove()
        for key, value in dict(action=ACTIONS.index(action), clip=used.index(m["clip"]), other=back, loads=m.get("loads", False), aimed=m.get("aimed", True),
                               keys=[unreal.Vector2D(*k) for k in m.get("keys", ())], **{k: m.get(k, 0) for k in ("begin", "end", "follow", "steps")}, blend=m.get("blend", 0.06), **facts.get("aims", {}).get(m["clip"], {})).items():
            row.set_editor_property(key, unreal.Vector(*value) if key == "point" else value)
        moves.append(row)
    grips = []
    for name in used if "grips" in facts else ():
        row, known = unreal.CalKitGrip(), facts["grips"][name]
        row.set_editor_property("turn", [unreal.Quat(*q) for q in known["turn"]])
        for key in ("down_left", "down_right"):
            row.set_editor_property(key, known[key])
        grips.append(row)
    asset.set_editor_property("grips", grips)
    asset.set_editor_property("shafts", [])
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
        asset.set_editor_property("upper_body", kit.get("upper", False))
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

        def copy(a, b):
            if not b.is_file() or b.stat().st_size != a.stat().st_size:
                b.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(a, b)
        for pack in dict.fromkeys([weapon, *(m["of"] for _, m, _ in rows_of(kit) if "of" in m)]):
            kind = KITS[pack]
            source = Path(os.environ.get("CALYX_KITS") or (note.read_text(encoding="utf-8-sig").strip().strip('"') if note.is_file() else CACHE / "fab-inspect/Content")) / kind["folder"]
            parts = (kind.get("clips", "Animations"), kind.get("meshes", "Meshes"))
            if not (source / parts[0]).is_dir():
                raise SystemExit(f"{source} has no {parts[0]}. Add {kind['listing']} to a project with the editor's Fab window, and name that project's Content "
                                 f"folder in CALYX_KITS or {note}.\nThe game plays without it, with its drawn poses.")
            for part in parts:
                for file in (source / part).rglob("*.uasset"):
                    copy(file, content / kind["folder"] / file.relative_to(source))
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
