"""Play the scripted movement check in the game, then measure what the Seeker's feet and torso did.

python scripts/check_stride.py                     run it, about a minute after loading
python scripts/check_stride.py --read <directory>  measure an earlier stride.csv again, starts nothing
python scripts/check_stride.py --film              strips of pictures from a fixed side instead: walk, start, stop, jog, sprint, pivot, strafe, jump, backward
Add --made to either run to see the movement made in code, which is what plays without the captured clips.

Every row describes one finished frame: feet, body and capsule together. The pictures come from a second pass, so they
cannot touch the numbers. Writes summary.json beside stride.csv. Hard faults fail the run, the rest is listed for a person to judge.
"""
import argparse
import csv
import json
import math
import time
from pathlib import Path

SHOTS = ("jog_play", "idle_front", "walk_side", "jog_quarter", "sprint_side", "reverse_front", "dodge_quarter")
FILM = dict(walk=8, start=8, stop=8, jog=8, sprint=8, pivot=7, strafe=8, strafe_left=8, jump=9, back=9, aim_back=8, aim_back_left=8, aim_back_right=8,
            jump_up=9, jump_land=9, sprint_hands=8, sprint_bow=8, jog_cape=8, sprint_cape=8)
BACK = dict(back=0, back_left=0, about=0, aim_back=180, aim_back_left=135, aim_back_right=135)  # degrees the chest should be off the way she goes
MAX_OFF_WAY = 35       # degrees between where the chest should face when going backward and where it does. A raised weapon takes 25 by itself
MAX_STILL_STEPS = 2    # feet put down again after a landing with no key held
MAX_SETTLE = 0.8       # seconds after that landing until both feet rest
MAX_HAND_JUMP = 8.0    # cm a hand may leave the line of its neighbours in one frame of a run
HITCH = 0.034          # seconds. A longer frame, and the one after it, is left out of every motion number
MOVING = ("walk", "jog", "sprint", "reverse_slow", "reverse_fast", "guard_strafe", "guard_back", "circle", "corners")
# Hard limits. Each means something is plainly broken, not merely unattractive.
MAX_DRIFT = 6.0        # cm a planted ball of the foot may wander
MAX_SINK = -4.0        # cm the ball may be below the floor
MAX_STALE = 0.5        # cm between the gathered pose input and the body
# A foot that stops dead from a full sprint swing already makes about 15, so only more than that is a fault. Half as much is listed.
JUMP = dict(foot=22.0, hips=5.0, head=6.0, chest=16.0)  # one frame out of line with both neighbours, cm and degrees
MAX_TURN_LAG = 0.16    # seconds from the opposite key to the chest being half way round. Smoothing may not be bought with lag
TOE_OFF = 0.035        # seconds after a plant in which a foot rolling off its toes is still low, and should be
# Measured in stride-20270101-061204, before turns and stride changes were eased. Foot and chest are the worst single-frame
# jumps in cm and degrees, skid is the longest slide near the floor in cm. Clearly worse than this is a regression and fails.
BEFORE = dict(
    walk=(6.5, 5.6, 48.2), jog=(6.1, 2.1, 0), jog_stop=(3.0, 6.0, 28.4), sprint=(4.8, 4.3, 0), sprint_stop=(4.2, 6.4, 8.6),
    reverse_slow=(10.0, 6.8, 4.2), reverse_fast=(16.7, 13.5, 0), reverse_stop=(2.6, 6.8, 7.3), guard_strafe=(8.9, 3.9, 95.1),
    guard_back=(3.4, 0.2, 0), guard_stop=(2.2, 0.5, 23.1), circle=(4.7, 1.7, 2.7), corners=(9.3, 6.4, 6.9),
    corner_stop=(2.6, 1.2, 16.4), run_jump=(7.7, 6.0, 0), land_stop=(2.8, 6.9, 4.7), dodge_run=(7.6, 5.7, 0),
    dodge_stop=(6.7, 2.7, 4.5), sidestep=(6.7, 5.9, 0), rest=(3.4, 0.8, 3.9),
)

# The same for the captured clips, from stride-20270102-031021, the run in which they were accepted. A real leg swings faster than the older,
# smoother one, most of all where a strafe turns into a step back, so a foot's largest jump is higher. JUMP holds for both.
CAPTURED = dict(
    walk=(3.2, 1.1, 0), jog=(4.4, 1.3, 0), jog_stop=(5.1, 1.5, 0), sprint=(6.8, 2.3, 0), sprint_stop=(4.1, 1.5, 0),
    reverse_slow=(9.7, 2.6, 0), reverse_fast=(7.7, 4.0, 0), reverse_stop=(3.5, 2.0, 0), guard_strafe=(5.2, 4.8, 0), guard_back=(9.9, 1.0, 0),
    guard_stop=(3.6, 1.4, 0), circle=(7.1, 2.2, 0), corners=(9.0, 3.9, 0), corner_stop=(3.8, 1.7, 0), run_jump=(7.0, 2.4, 0),
    land_stop=(4.4, 1.6, 0), dodge_run=(6.6, 1.8, 0), dodge_stop=(5.3, 2.0, 5.3), sidestep=(6.3, 3.4, 0), rest=(2.8, 0.8, 0),
    # Added on 2 January 2027 with the backward runs and the longer jumps, from stride-20270102-041305.
    back=(5.5, 1.5, 0), back_left=(6.5, 1.5, 0), about=(5.7, 2.9, 0), aim_back=(4.9, 2.3, 0), aim_back_left=(3.6, 2.5, 0), aim_back_right=(4.3, 0.6, 0),
    jump_still=(5.0, 1.1, 0), jump_release=(5.3, 2.1, 0), sprint_bow=(8.4, 1.8, 0),
)


def pct(values, p):
    v = sorted(values)
    return v[min(len(v) - 1, round(p * (len(v) - 1)))] if v else 0.0


def turn(a, b):
    return (a - b + 180) % 360 - 180


def load(path):
    with open(path, newline="", encoding="utf-8-sig") as f:
        return [{k: v if k == "part" else float(v) for k, v in row.items()} for row in csv.DictReader(f)]


def plants(rows, clean, side):
    """Stretches with the foot held. The flag can be a frame out either way, so the first and last frame are dropped."""
    found, start = [], None
    for i in range(len(rows) + 1):
        held = i < len(rows) and rows[i][side + "lock"] > .5 and not rows[i]["falling"] and clean[i]
        if held and start is None:
            start = i
        elif not held and start is not None:
            run = range(start + 1, i - 1)
            if len(run) >= 2:
                xs, ys = ([rows[j][side + c] for j in run] for c in "xy")
                mx, my = pct(xs, .5), pct(ys, .5)
                found.append(dict(part=rows[run[0]]["part"], t=round(rows[run[0]]["t"], 3), side=side, seconds=round(sum(rows[j]["dt"] for j in run), 3),
                                  drift=round(max(math.hypot(x - mx, y - my) for x, y in zip(xs, ys)), 2),
                                  lift=round(max(rows[j][side + "z"] for j in run) - min(rows[j][side + "z"] for j in run), 2)))
            start = None
    return found


def spikes(rows, clean):
    """Single frames that leave the line between their neighbours, measured against the body so that running does not count."""
    found = []
    for a, b, c, ok in zip(rows, rows[1:], rows[2:], (all(clean[i:i + 3]) for i in range(len(rows) - 2))):
        if not ok:
            continue
        share = b["dt"] / max(b["dt"] + c["dt"], 1e-6)
        def off(names, body):
            d = [b[n] - m * b[o] - ((a[n] - m * a[o]) * (1 - share) + (c[n] - m * c[o]) * share) for n, o, m in zip(names, "xyz", body)]
            return math.sqrt(sum(v * v for v in d))
        size = dict(foot=max(off(("lx", "ly", "lz"), (1, 1, 0)), off(("rx", "ry", "rz"), (1, 1, 0))),
                    hips=off(("px", "py", "pz"), (1, 1, 0)), head=off(("hx", "hy", "hz"), (1, 1, 0)),
                    chest=abs(turn(b["chest_yaw"] + b["yaw"], a["chest_yaw"] + a["yaw"]) * (1 - share) - turn(c["chest_yaw"] + c["yaw"], b["chest_yaw"] + b["yaw"]) * share))
        found += [dict(what=k, size=round(v, 1), part=b["part"], t=round(b["t"], 3)) for k, v in size.items() if v > JUMP[k] / 2]
    worst = {}
    for s in found:
        key = s["what"], s["part"]
        s["over"] = round(s["size"] / JUMP[s["what"]], 2)
        s["times"] = worst[key]["times"] + 1 if key in worst else 1
        worst[key] = dict(max(s, worst.get(key, s), key=lambda x: x["over"]), times=s["times"])
    return sorted(worst.values(), key=lambda s: -s["over"])


def unevenness(rows, clean, name):
    """Every frame's departure from the line between its neighbours, for the feet and for the chest heading."""
    feet, chest = [], []
    for i in range(1, len(rows) - 1):
        a, b, c = rows[i - 1:i + 2]
        if b["part"] != name or not all(clean[i - 1:i + 2]):
            continue
        share = b["dt"] / max(b["dt"] + c["dt"], 1e-6)
        for s in "lr":
            rel = [[q[s + "x"] - q["x"], q[s + "y"] - q["y"], q[s + "z"]] for q in (a, b, c)]
            feet.append(math.dist(rel[1], [u * (1 - share) + w * share for u, w in zip(rel[0], rel[2])]))
        h = [q["chest_yaw"] + q["yaw"] for q in (a, b, c)]
        chest.append(abs(turn(h[1], h[0]) * (1 - share) - turn(h[2], h[1]) * share))
    return feet, chest


def skids(rows, clean, base):
    """Distance a foot travels near the floor while nothing holds it. Leaving the ground over the toes does not count."""
    worst = {}
    for s in "lr":
        since, run = 9.0, 0.0
        for i in range(1, len(rows)):
            a, b = rows[i - 1], rows[i]
            held = a[s + "lock"] > .5 or b[s + "lock"] > .5
            since = 0.0 if held else since + b["dt"]
            step = math.hypot(b[s + "x"] - a[s + "x"], b[s + "y"] - a[s + "y"])
            low = max(a[s + "z"], b[s + "z"]) < base[s + "z"] + 1.5
            if held or since < TOE_OFF or not low or not clean[i] or a["falling"] or b["falling"] or step < 60 * b["dt"]:
                run = 0.0
                continue
            run += step
            if run > worst.get(b["part"], (0, 0))[0]:
                worst[b["part"]] = run, b["t"]
    return worst


def turn_lag(rows, each=.45, name="reverse_slow"):
    """Seconds from each opposite key until the chest is half way to the new direction."""
    here, found = [r for r in rows if r["part"] == name], []
    for k in range(1, 9):
        i = next((i for i, r in enumerate(here) if r["part_t"] >= k * each - .001), None)
        if not i:
            continue
        heading = lambda r: r["chest_yaw"] + r["yaw"]
        need, gone = abs(turn(here[i]["view"] + (90 if k % 2 else -90), heading(here[i - 1]))) / 2, 0.0
        for a, b in zip(here[i - 1:], here[i:]):
            gone += turn(heading(b), heading(a))
            if abs(gone) >= need:
                found.append(b["part_t"] - k * each)
                break
    return round(pct(found, .5), 3) if found else None


def backward(rows, clean, base, name):
    """Running backwards: does the chest keep facing the aim, or come round to the way she goes, and do the feet carry her that way?"""
    here = [i for i, r in enumerate(rows) if r["part"] == name and (1.15 < r["part_t"] < 1.4 if name == "about" else r["part_t"] > .5) and clean[i] and clean[i - 1]]
    if not here:
        return None
    way, low = [], []
    for i in here:
        a, b = rows[i - 1], rows[i]
        speed = math.hypot(b["vx"], b["vy"])
        if speed < 100:
            continue
        way.append(turn(b["chest_yaw"] + b["yaw"], math.degrees(math.atan2(b["vy"], b["vx"]))))
        for s in "lr":  # a foot on the floor goes back under the body exactly as fast as the body goes on
            if b[s + "lock"] > .5 or max(a[s + "z"], b[s + "z"]) < base[s + "z"] + 1.5:
                step = [(b[s + c] - b[c] - a[s + c] + a[c]) / max(b["dt"], 1e-4) for c in "xy"]
                low.append(-(step[0] * b["vx"] + step[1] * b["vy"]) / speed ** 2)
    plants = sum(1 for i in here for s in "lr" if rows[i][s + "lock"] > .5 and rows[i - 1][s + "lock"] < .5)
    return dict(chest_from_way=round(pct([abs(w) for w in way], .5)), foot_against_way=[round(pct(low, .05), 2), round(pct(low, .5), 2)], steps_per_s=round(plants / sum(rows[i]["dt"] for i in here), 1))


def jump(rows, base, name):
    """How high the hips go beside the capsule, and what the feet do once she is down and nothing is held."""
    here = [r for r in rows if r["part"] == name]
    air = [r for r in here if r["falling"] > .5]
    if not air or here[-1]["falling"] > .5:
        return None
    ground, down = here[0]["z"], air[-1]["part_t"] + air[-1]["dt"]
    after = [r for r in here if r["part_t"] >= down]
    still = [r for r in after if math.hypot(r["vx"], r["vy"]) < 5]
    steps, last = 0, {}
    for s in "lr":  # every time a foot comes down somewhere else, with the capsule at rest
        spot = None
        for r in still:
            if r[s + "lock"] > .5:
                if spot and math.hypot(r[s + "x"] - spot[0], r[s + "y"] - spot[1]) > 4:
                    steps += 1
                spot = r[s + "x"], r[s + "y"]
        moved = [b["part_t"] - down for a, b in zip(still, still[1:]) if math.dist([a[s + c] for c in "xyz"], [b[s + c] for c in "xyz"]) > 20 * b["dt"]]
        last[s] = max(moved, default=0)
    hips = [b["part_t"] - down for a, b in zip(still, still[1:]) if math.dist([a["p" + c] for c in "xyz"], [b["p" + c] for c in "xyz"]) > 15 * b["dt"]]
    return dict(capsule_rise=round(max(r["z"] for r in air) - ground, 1), hips_rise=round(max(r["z"] + r["pz"] for r in air) - ground - base["pz"], 1),
                hips_above_soles=[round(min(r["pz"] for r in air) - base["pz"], 1), round(max(r["pz"] for r in air) - base["pz"], 1)],
                squat_after=round(min(r["pz"] for r in after) - base["pz"], 1), steps_when_still=steps, feet_at_rest_after=round(max(last.values()), 2),
                hips_at_rest_after=round(max(hips, default=0), 2))


def hands(rows, clean, name):
    """Hands seen from the chest's own heading. A fist that changes its mind more often than the legs do is flailing."""
    here = [i for i, r in enumerate(rows) if r["part"] == name and r["part_t"] > .45 and clean[i]]
    if len(here) < 20 or "lhx" not in rows[0]:
        return None
    seconds = sum(rows[i]["dt"] for i in here)
    out = dict(clips_per_s=round(sum(rows[i]["clip"] != rows[i - 1]["clip"] for i in here) / seconds, 1),
               steps_per_s=round(sum(rows[i][s + "lock"] > .5 and rows[i - 1][s + "lock"] < .5 for i in here for s in "lr") / seconds, 1))
    for s, side in (("l", "left"), ("r", "right")):
        path = []  # with None where a slow frame was left out
        for n, i in enumerate(here):
            if n and here[n - 1] != i - 1:
                path.append(None)
            r, yaw = rows[i], math.radians(rows[i]["yaw"])
            dx, dy = r[s + "hx"] - r["px"], r[s + "hy"] - r["py"]
            path.append((dx * math.cos(yaw) + dy * math.sin(yaw), -dx * math.sin(yaw) + dy * math.cos(yaw), r[s + "hz"] - r["pz"]))
        whole = [p for p in path if p]
        ends, peak, way = 0, whole[0][0], 0  # turning points of the swing, fore and aft, of more than 4 cm
        for p in whole:
            if way >= 0 and p[0] > peak or way <= 0 and p[0] < peak:
                peak = p[0]
                way = way or (1 if p[0] > whole[0][0] + 4 else -1 if p[0] < whole[0][0] - 4 else 0)
            elif abs(p[0] - peak) > 4:
                ends, way, peak = ends + 1, -1 if p[0] < peak else 1, p[0]
        speed = [math.dist(a, b) * 60 for a, b in zip(path, path[1:]) if a and b]
        off = [math.dist(b, [(u + w) / 2 for u, w in zip(a, c)]) for a, b, c in zip(path, path[1:], path[2:]) if a and b and c]
        out[side] = dict(swing=[round(max(p[n] for p in whole) - min(p[n] for p in whole)) for n in range(3)], speed_p95=round(pct(speed, .95)),
                         per_frame=round(max(speed, default=0) / 60, 1), jump=round(max(off, default=0), 1), turns_per_s=round(ends / seconds, 1))
    return out


def measure(rows):
    clean = [r["dt"] < HITCH and (i == 0 or rows[i - 1]["dt"] < HITCH) for i, r in enumerate(rows)]
    held = [p for s in "lr" for p in plants(rows, clean, s)]
    jumps = spikes(rows, clean)
    rest = [r for r in rows if r["part"] == "idle" and r["part_t"] > .6] or rows[:1]
    base = {k: pct([r[k] for r in rest], .5) for k in ("lz", "rz", "pz", "chest_fwd", "chest_side")}
    parts, slid = {}, skids(rows, clean, base)
    for name in dict.fromkeys(r["part"] for r in rows):
        idx = [i for i, r in enumerate(rows) if r["part"] == name and clean[i]]
        here = [rows[i] for i in idx]
        if not here:
            continue
        skate = []  # a foot that is down and sliding although nothing holds it
        for i in idx:
            if i == 0 or not clean[i - 1] or rows[i]["falling"] or rows[i - 1]["falling"]:
                continue
            a, b = rows[i - 1], rows[i]
            for s in "lr":
                if max(a[s + "z"], b[s + "z"]) < base[s + "z"] + 1.5:
                    skate.append(math.hypot(b[s + "x"] - a[s + "x"], b[s + "y"] - a[s + "y"]) / max(b["dt"], 1e-4))
        twist = [turn(r["chest_yaw"], r["hips_yaw"]) for r in here]
        span = lambda v: [round(pct(v, .05), 1), round(pct(v, .95), 1)]
        mine = [p for p in held if p["part"] == name]
        feet, chest = unevenness(rows, clean, name)
        world = [r["chest_yaw"] + r["yaw"] - r["view"] for r in here]
        rate = [abs(turn(rows[i]["chest_yaw"] + rows[i]["yaw"], rows[i - 1]["chest_yaw"] + rows[i - 1]["yaw"])) / max(rows[i]["dt"], 1e-4) for i in idx if i and clean[i - 1]]
        parts[name] = dict(
            foot_jump=dict(p95=round(pct(feet, .95), 1), max=round(max(feet, default=0), 1)), chest_jump=round(max(chest, default=0), 1),
            skid=round(slid.get(name, (0, 0))[0], 1), chest_rate=round(max(rate, default=0)), chest_sway=span([turn(w, 0) for w in world]),
            seconds=round(sum(r["dt"] for r in here), 2), frames=len(here), speed=round(pct([math.hypot(r["vx"], r["vy"]) for r in here], .5)),
            plants=len(mine), drift_max=max((p["drift"] for p in mine), default=0),
            down_share=round(sum(r["llock"] > .5 or r["rlock"] > .5 for r in here) / len(here), 2),
            low_foot_speed=dict(p50=round(pct(skate, .5)), p95=round(pct(skate, .95)), samples=len(skate)),
            foot_low=round(min(min(r["lz"], r["rz"]) for r in here), 1), foot_high=round(max(max(r["lz"], r["rz"]) for r in here), 1),
            feet_closest=round(min(math.dist((r["lx"], r["ly"], r["lz"]), (r["rx"], r["ry"], r["rz"])) for r in here), 1),
            hips_height=span([r["pz"] - base["pz"] for r in here]), chest_over_hips=span(twist),
            lean_forward=span([r["chest_fwd"] - base["chest_fwd"] for r in here]), lean_right=span([r["chest_side"] - base["chest_side"] for r in here]),
            head_yaw=span([r["head_yaw"] for r in here]), knee_bend=span([r[k] for r in here for k in ("lknee", "rknee")]))

    faults, look = [], []
    for p in sorted(held, key=lambda p: -p["drift"]):
        if p["drift"] > MAX_DRIFT:
            faults.append(f"{p['part']} at {p['t']} s: planted {'left' if p['side'] == 'l' else 'right'} foot wandered {p['drift']} cm")
    for s in jumps:
        text = f"{s['part']} at {s['t']} s: {s['what']} {'jumped' if s['over'] > 1 else 'jerked'} {s['size']} {'degrees' if s['what'] == 'chest' else 'cm'} in one frame, {s['times']} such frames"
        (faults if s["over"] > 1 else look).append(text)
    # The flat floor is the reference, so a jump and its landing are judged by eye.
    sunk = [r for r in rows if not r["falling"] and min(r["lz"], r["rz"]) < MAX_SINK]
    if sunk:
        faults.append(f"{sunk[0]['part']} at {sunk[0]['t']:.3f} s: a foot is {min(min(r['lz'], r['rz']) for r in sunk):.1f} cm into the floor, {len(sunk)} frames")
    stale = max(r["stale"] for r in rows)
    if stale > MAX_STALE:
        look.append(f"the pose input was gathered {stale:.1f} cm from where the body ended the frame, so check the tick order")
    for name, (foot, twist, skid) in (CAPTURED if len({r.get("clip", -1) for r in rows}) > 2 else BEFORE).items():
        p = parts.get(name)
        if not p:
            continue
        for what, now, was, room, unit in (("a foot jumps", p["foot_jump"]["max"], foot, 3, "cm in one frame"), ("the chest jumps", p["chest_jump"], twist, 1.5, "degrees in one frame"), ("a foot skids", p["skid"], skid, 8, "cm")):
            if now > was * 1.15 + room:
                faults.append(f"{name}: {what} {now} {unit}, and it was {was} before, so this got worse")
        if p["skid"] > 15:
            look.append(f"{name}: a foot skids {p['skid']} cm near the floor at {slid[name][1]:.3f} s, not counting toe-off")
    lag = turn_lag(rows)
    if lag is None:
        faults.append("reverse_slow: the chest never came half way round")
    elif lag > MAX_TURN_LAG:
        faults.append(f"reverse_slow: the chest needs {lag} s to come half way round, more than {MAX_TURN_LAG}, which feels late")
    want = dict(walk=(150, 220), jog=(500, 600), sprint=(600, 780))
    for name, (low, high) in want.items():
        speed = parts.get(name, {}).get("speed", 0)
        if not low <= speed <= high:
            faults.append(f"{name} ran at {speed} cm/s, expected {low} to {high}")
    for name, flag in (("jump", "falling"), ("run_jump", "falling"), ("dodge_run", "dodging"), ("sidestep", "dodging"), ("sprint", "sprinting"), ("guard_strafe", "guard")):
        if not any(r[flag] > .5 for r in rows if r["part"] == name):
            faults.append(f"{name}: the game never reported {flag}")
    for name in MOVING:
        p = parts.get(name)
        if not p:
            faults.append(f"{name} has no usable frames")
            continue
        if not p["plants"]:
            look.append(f"{name}: no foot was ever held")
        if p["low_foot_speed"]["samples"] > 5 and p["low_foot_speed"]["p95"] > 250:
            look.append(f"{name}: a foot near the floor slides at up to {p['low_foot_speed']['p95']} cm/s")
        if p["feet_closest"] < 7:
            look.append(f"{name}: the feet come within {p['feet_closest']} cm of each other")
        if p["knee_bend"][0] < 2:
            look.append(f"{name}: a knee is straight")
        if name in ("walk", "jog", "sprint") and p["chest_over_hips"][1] - p["chest_over_hips"][0] < 4:
            look.append(f"{name}: the chest turns only {p['chest_over_hips'][1] - p['chest_over_hips'][0]:.1f} degrees against the hips, which looks stiff")
    if {"jog", "sprint"} <= parts.keys() and parts["sprint"]["lean_forward"][1] < parts["jog"]["lean_forward"][1] + 2:
        look.append("sprint: leans no further than the jog")

    extra = dict(back={n: backward(rows, clean, base, n) for n in BACK}, jump={n: jump(rows, base, n) for n in ("jump_still", "run_jump", "jump_release")},
                 hands={n: hands(rows, clean, n) for n in ("jog", "sprint", "sprint_bow")})
    for name, b in extra["back"].items():
        if b and abs(b["chest_from_way"] - BACK[name]) > MAX_OFF_WAY:
            faults.append(f"{name}: the chest faces {b['chest_from_way']} degrees from the way she runs, expected about {BACK[name]}")
        if b and b["foot_against_way"][1] < 0.8:
            faults.append(f"{name}: the feet do not carry her the way she goes ({b['foot_against_way'][1]} of it)")
    for name, j in extra["jump"].items():
        if not j:
            continue
        if j["hips_rise"] > j["capsule_rise"] + 2:
            faults.append(f"{name}: the hips rise {j['hips_rise']} cm, more than the {j['capsule_rise']} cm of the jump itself")
        if name != "run_jump" and (j["steps_when_still"] > MAX_STILL_STEPS or j["feet_at_rest_after"] > MAX_SETTLE):
            faults.append(f"{name}: {j['steps_when_still']} steps on the spot after the landing, feet at rest after {j['feet_at_rest_after']} s")
    for name, h in extra["hands"].items():
        for side in ("left", "right") if h else ():
            if h[side]["jump"] > MAX_HAND_JUMP:
                faults.append(f"{name}: the {side} hand jumps {h[side]['jump']} cm in one frame")
    steady = [r for r in rows if r["t"] > .5]
    cost = {k: dict(p50=round(pct([r[k] for r in steady], .5), 2), p95=round(pct([r[k] for r in steady], .95), 2)) for k in ("game_ms", "render_ms", "gpu_ms")}
    cost["frame_ms"] = {n: round(pct([r["dt"] * 1000 for r in steady], p), 2) for n, p in (("p50", .5), ("p95", .95), ("p99", .99), ("max", 1))}
    left_out = clean.count(False)
    if left_out > len(rows) * .05:
        look.append(f"{left_out} of {len(rows)} frames were too slow to measure, so run it again on a quieter machine")
    return dict(faults=faults, look=look, rows=len(rows), left_out=left_out, performance=cost, turn_lag=lag, parts=parts, **extra, spikes=jumps[:30],
                worst_plants=sorted(held, key=lambda p: -p["drift"])[:12])


def report(out):
    path = out / "stride.csv"
    rows = load(path) if path.is_file() else []
    if not rows:
        return ["no stride.csv was written"]
    s = measure(rows)
    (out / "summary.json").write_text(json.dumps(s, indent=1), encoding="utf-8")
    print(f"{'part':13}{'cm/s':>5}{'plants':>7}{'drift':>6}{'low-foot p95':>13}{'foot max':>9}{'hips':>13}{'chest/hips':>14}{'lean fwd':>13}{'lean right':>13}")
    for n, p in s["parts"].items():
        r = lambda k: "{:.0f} to {:.0f}".format(*p[k])
        print(f"{n:13}{p['speed']:5}{p['plants']:7}{p['drift_max']:6.1f}{p['low_foot_speed']['p95']:13}{p['foot_high']:9.1f}{r('hips_height'):>13}{r('chest_over_hips'):>14}{r('lean_forward'):>13}{r('lean_right'):>13}")
    print(f"\n{'part':13}{'foot jump p95':>14}{'max':>6}{'chest jump':>11}{'chest deg/s':>12}{'skid cm':>9}{'chest from view':>17}")
    for n, p in s["parts"].items():
        print(f"{n:13}{p['foot_jump']['p95']:14}{p['foot_jump']['max']:6}{p['chest_jump']:11}{p['chest_rate']:12}{p['skid']:9}{'{:.0f} to {:.0f}'.format(*p['chest_sway']):>17}")
    for kind in ("back", "jump", "hands"):
        for n, v in s[kind].items():
            print(f"{kind} {n:15}", json.dumps(v))
    print("Chest half way round after an opposite key:", s["turn_lag"], "s")
    print("Performance:", json.dumps(s["performance"]))
    print("\n".join(["Look: " + x for x in s["look"]] + ["Fault: " + x for x in s["faults"]]))
    return s["faults"]


def strips(out):
    """Lay the pictures of each part side by side, left to right in time."""
    from PIL import Image
    missing = []
    for name, count in FILM.items():
        files = [out / f"{name}_{i}.png" for i in range(count)]
        missing += [f"{f.name} is missing" for f in files if not f.is_file()]
        shots = [Image.open(f).convert("RGB") for f in files if f.is_file()]
        if not shots:
            continue
        w, h = shots[0].size
        half = round(h * .33)
        cells = [s.crop((w // 2 - half, 0, w // 2 + half, h)).resize((round(half * 1.1), round(h * .55))) for s in shots]
        sheet = Image.new("RGB", (sum(c.width for c in cells), cells[0].height))
        for i, c in enumerate(cells):
            sheet.paste(c, (i * c.width, 0))
        sheet.save(out / f"strip_{name}.png")
    return missing


def run(film=False, made=False):
    from local_runtime import LocalRuntime, ROOT
    out = ROOT / "results" / (time.strftime("stride-%Y%m%d-%H%M%S") + ("-film" if film else "") + ("-made" if made else ""))
    out.mkdir(parents=True, exist_ok=False)
    print("Report:", out, flush=True)
    with LocalRuntime(out, quiet=True, drawn=1, plain=0) as rt:
        game = rt.start("stride", [
            "/Game/Calyx/Clearing", "-game", "-RenderOffscreen", "-windowed", "-ForceRes",
            *(("-ResX=1280", "-ResY=720", "-CalyxStrideFilm") if film else ("-ResX=1920", "-ResY=1080")),
            "-notracethreading", "-CalyxStrideCheck=" + str(out),
            "-ExecCmds=t.MaxFPS 60,t.IdleWhenNotForeground 0" + (",calyx.Motion 0" if made else ""),
        ], render=True)
        rt.until(lambda: game.poll() is not None, 240, f"Check {out / 'stride.log'}")
    log = out / "stride.log"
    lines = log.read_text(encoding="utf-8", errors="replace").splitlines() if log.is_file() else []
    print("\n".join(s for s in lines if "STRIDE " in s or "Motion: " in s))
    faults = [] if film else report(out)
    faults += [s for s in lines if "LogCalyx: Error:" in s or "Ensure condition failed" in s or "Fatal error" in s][:3]
    faults += strips(out) if film else [f"{n}.png is missing" for n in SHOTS if not (out / (n + ".png")).is_file()]
    if game.returncode or not any("STRIDE PASS" in s for s in lines):
        faults.insert(0, f"the run did not finish, exit code {game.returncode}")
    if faults:
        raise SystemExit("Stride check failed:\n  " + "\n  ".join(faults) + f"\nSee {out}")
    print("Stride check passed:", out)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--read", type=Path, help="measure an earlier result again")
    parser.add_argument("--film", action="store_true", help="strips of pictures instead of numbers")
    parser.add_argument("--made", action="store_true", help="the movement made in code instead of the captured clips")
    chosen = parser.parse_args()
    if chosen.read is None:
        run(chosen.film, chosen.made)
    elif report(chosen.read):
        raise SystemExit(1)
