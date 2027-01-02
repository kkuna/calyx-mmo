"""Photograph every attack of one weapon as a strip and measure the body in every frame of it.

python scripts/check_fight.py HunterBow              ArcSpear, HunterBow, ShockMaul, PulseStaff or MenderStaff, in about a minute
python scripts/check_fight.py HunterBow --made       with the drawn poses instead of the recorded clips
python scripts/check_fight.py HunterBow --front      from ahead of her instead of from her right
python scripts/check_fight.py --read <result>        measure an earlier result again

Fails if the blow is not where the server has it, if a hand jumps, if a planted foot slides, with the bow if it does not point at the aim when the
arrow leaves, or with the recorded spear if its point is not on the line she aims along when a blow lands. Strips and fight.csv go to results/fight-<time>-<weapon>. Uses a private game on this PC, no profile and no network.
"""
import argparse
import csv
import math
from pathlib import Path
import time

WEAPONS = ("ArcSpear", "HunterBow", "ShockMaul", "PulseStaff", "MenderStaff")
ARROWS = (8, 9, 10, 11)  # ECalAction: Arrow, Fire, Frost, Tear. Volley goes up in the air
HAND_JUMP = 24.0  # cm the hand may leave its path by in a sixtieth of a second. A blow itself moves it faster than that, evenly
THRUSTS = {1: 0.20, 2: 0.20, 3: 0.30, 6: 0.20}  # ECalAction: Thrust1 to Thrust3 and Slam, and when the server has them land (Config/Weapons.json)
SHAFT = 126.7  # cm from her fist to the point of the spear
AIM = 30.0  # degrees, the way she faces in CalyxFightFilm.cpp
OFF_AIM = 3.0  # degrees the point may be to one side, seen from the middle of her
SLIDE = 3.0  # cm a planted foot may wander


def load(out):
    with open(out / "fight.csv", newline="") as f:
        return [{k: v if k == "scene" else float(v) for k, v in r.items()} for r in csv.DictReader(f) if r["scene"] != "warm"]


def spear_aim(name, part):
    """Where the point is as each blow lands: degrees to the right of the aim, seen from her middle, and cm past that line."""
    out = []
    for action, lands in THRUSTS.items():
        for a, now, b in zip(part, part[1:], part[2:]):  # a row has the age of this frame and the body as it was last drawn, so the body of this age is in the next
            if a["action"] == now["action"] == b["action"] == action and a["age"] < lands - 1e-3 <= now["age"]:
                x, y = (b["g" + k] + SHAFT * b["gf" + k] for k in "xy")
                turn = math.radians((b["yaw"] - AIM + 180) % 360 - 180)
                right, ahead = -x * math.cos(turn) + y * math.sin(turn), y * math.cos(turn) + x * math.sin(turn)
                out.append((f"{name} {('', 'jab 1', 'jab 2', 'thrust', '', '', 'slam')[action]}", math.degrees(math.atan2(right, ahead)), right, ahead))
    return out


def measure(rows, spear=False):
    faults, scenes = [], {}
    for r in rows:
        scenes.setdefault(r["scene"], []).append(r)
    for name, part in scenes.items():
        part = part[6:]  # she was just put back on her mark
        jump, where, slide = 0.0, "", 0.0
        for hand in ("wl", "wr", "h", "p"):
            for a, b, c in zip(part, part[1:], part[2:]):
                off = math.dist([b[hand + k] for k in "xyz"], [(a[hand + k] + c[hand + k]) / 2 for k in "xyz"])
                if off > jump:
                    jump, where = off, f"{dict(wl='left hand', wr='right hand', h='head', p='hips')[hand]} at {b['t']:.2f}"
        for foot in "lr":
            start, last, settled = None, None, 0
            for r in part:
                gone = last and math.hypot(r[foot + "x"] - last[foot + "x"], r[foot + "y"] - last[foot + "y"]) > 100  # through a rift
                if gone:
                    settled = r["t"] + .1
                last = r
                if not r[foot + "lock"] or r["t"] < settled:
                    start = None
                elif start is None:
                    start = r
                else:
                    slide = max(slide, math.hypot(r[foot + "x"] - start[foot + "x"], r[foot + "y"] - start[foot + "y"]))
        aimed = ""
        loosed = next((r for r in part if r["action"] in ARROWS and r["age"] >= (0 if r["action"] == 8 else .5)), None)
        if loosed:
            want = math.radians(loosed["pitch"] * .95)
            off = math.degrees(math.acos(min(1, loosed["gfy"] * math.cos(want) + loosed["gfz"] * math.sin(want))))
            aimed = f", bow {off:.1f} degrees off the aim as the arrow leaves"
            if off > 4:
                faults.append(f"{name}: the bow points {off:.1f} degrees past the aim as the arrow leaves")
        for blow, off, right, ahead in spear_aim(name, part) if spear else ():
            print(f"  {blow:16} the point is {off:+5.1f} degrees to the right of the aim: {right:+4.0f} cm, {ahead:.0f} cm ahead")
            if abs(off) > OFF_AIM:
                faults.append(f"{blow}: the point is {off:+.1f} degrees to the right of the aim as it lands")
        print(f"  {name:9} largest jump {jump:5.1f} cm ({where}), planted foot wanders {slide:.1f} cm{aimed}")
        if jump > HAND_JUMP:
            faults.append(f"{name}: a jump of {jump:.1f} cm, {where}")
        if slide > SLIDE:
            faults.append(f"{name}: a planted foot slides {slide:.1f} cm")
    return faults


def strips(out, shots):
    from PIL import Image, ImageDraw
    faults = []
    for name in dict.fromkeys(r["scene"] for r in load(out)):
        files = [out / f"{name}_{i}.png" for i in range(shots)]
        if not all(f.is_file() for f in files):
            faults.append(f"{name}: a picture is missing")
            continue
        cells = []
        for f in files:
            s = Image.open(f).convert("RGB")
            w, h = s.size
            cells.append(s.crop((w // 2 - round(h * .4), round(h * .04), w // 2 + round(h * .4), h)).resize((320, 384)))
        sheet = Image.new("RGB", (320 * 6, 384 * ((shots + 5) // 6)))
        for i, c in enumerate(cells):
            sheet.paste(c, (i % 6 * 320, i // 6 * 384))
        ImageDraw.Draw(sheet).text((8, 6), name, fill="white", font_size=22)
        sheet.save(out / f"strip_{name}.png")
        for f in files:
            f.unlink()
    return faults


def run(weapon, made, front):
    from local_runtime import LocalRuntime, ROOT
    out = ROOT / "results" / (time.strftime("fight-%Y%m%d-%H%M%S-") + weapon.lower() + ("-made" if made else "") + ("-front" if front else ""))
    out.mkdir(parents=True, exist_ok=False)
    print("Report:", out, flush=True)
    with LocalRuntime(out, drawn=1, plain=0) as rt:
        game = rt.start("fight", [
            "/Game/Calyx/Clearing", "-game", "-RenderOffscreen", "-windowed", "-ForceRes", "-ResX=960", "-ResY=720", "-notracethreading",
            "-UseFixedTimeStep", "-FPS=60", "-CalyxFightFilm=" + str(out), "-CalyxFightWeapon=" + weapon, "-CalyxFightFrom=" + ("25" if front else "80"),
            "-ExecCmds=t.IdleWhenNotForeground 0" + (",calyx.Kits 0" if made else ""),
        ], render=True)
        rt.until(lambda: game.poll() is not None, 400, f"Check {out / 'fight.log'}")
    log = out / "fight.log"
    lines = log.read_text(encoding="utf-8", errors="replace").splitlines() if log.is_file() else []
    print("\n".join(s[s.index("LogCalyx"):] for s in lines if "LogCalyx" in s and ("FIGHT " in s or "Kit: " in s)))
    faults = [s for s in lines if "LogCalyx: Error:" in s or "Ensure condition failed" in s or "Fatal error" in s][:3]
    if game.returncode or not any("FIGHT PASS" in s for s in lines):
        raise SystemExit("\n  ".join(["Fight film failed:", f"the run did not finish, exit code {game.returncode}", *faults, f"See {out}"]))
    faults += measure(load(out), weapon == "ArcSpear" and any("recorded clips for the Spear" in s for s in lines) and not made) + strips(out, 12)
    if faults:
        raise SystemExit("Fight film failed:\n  " + "\n  ".join(faults) + f"\nSee {out}")
    print("Fight film passed:", out)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("weapon", nargs="?", choices=WEAPONS, default="HunterBow")
    parser.add_argument("--made", action="store_true")
    parser.add_argument("--front", action="store_true")
    parser.add_argument("--read", type=Path)
    chosen = parser.parse_args()
    if chosen.read:
        raise SystemExit("\n".join(measure(load(chosen.read), chosen.read.resolve().name.endswith("-arcspear"))) or None)
    run(chosen.weapon, chosen.made, chosen.front)
