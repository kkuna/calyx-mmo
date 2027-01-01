"""Photograph the heavy helm and shoulders of each quality on the Seeker: standing, drawing a bow, thrusting, rolling, sprinting, with cape, mantle and coat.

python scripts/check_armor_look.py                     every part, about two minutes
python scripts/check_armor_look.py --only front,close  just these, as named in CalyxArmorLookCheck.cpp
python scripts/check_armor_look.py --bones             no pictures: writes the poses to bones.csv for scripts/salvor_check.py

At every picture her body has to show what CalyxGearLooks names, and no cape or mantle where pauldrons are. Needs salvor_import.py. Uses a private game on this PC, no profile and no network. Asks for its turn every ten seconds while
another Unreal job runs or memory is short. Pictures, poses and the log go to results/armorlook-<time>. In an editor build the console
command Calyx.ArmorLook epic puts the pieces on your own Seeker. check_look_peers.py covers what friends see.
"""
import argparse
import struct
import time

import psutil

from local_runtime import LocalRuntime, ROOT

SIZE = (1600, 900)


def players_game():
    """The player's own game comes first. It runs from cache/staged."""
    return any((p.info["name"] or "").lower().startswith("calyx") and "staged" in (p.info["exe"] or "").lower()
               for p in psutil.process_iter(["name", "exe"]))


def attempt(only, bones):
    if players_game():
        raise RuntimeError("Calyx is open.")
    out = ROOT / "results" / time.strftime("armorlook-%Y%m%d-%H%M%S")
    out.mkdir(parents=True, exist_ok=False)
    args = ["/Game/Calyx/Clearing", "-game", "-notracethreading", "-CalyxArmorLook=" + str(out),
            "-ExecCmds=t.MaxFPS 60,t.IdleWhenNotForeground 0,r.MotionBlurQuality 0"]
    args += ["-CalyxArmorLookOnly=" + only] if only else []
    args += ["-nullrhi", "-CalyxArmorLookBones"] if bones else ["-RenderOffscreen", "-windowed", "-ForceRes", f"-ResX={SIZE[0]}", f"-ResY={SIZE[1]}"]
    with LocalRuntime(out, drawn=int(not bones), plain=int(bones)) as rt:
        print("Report:", out, flush=True)
        game = rt.start("armorlook", args, render=not bones)
        rt.until(lambda: game.poll() is not None, 480, f"Check {out / 'armorlook.log'}")
    return out, game.returncode


def run(only, bones, patience):
    deadline = time.monotonic() + patience * 60
    while True:
        try:
            out, code = attempt(only, bones)
            break
        except RuntimeError as busy:  # its own message says whether another run, the player or memory is in the way
            if time.monotonic() > deadline or "non-local" in str(busy):
                raise
            for empty in (ROOT / "results").glob("armorlook-*"):
                if not any(empty.iterdir()):
                    empty.rmdir()
            print(time.strftime("%H:%M:%S"), busy, "Waiting ten seconds.", flush=True)
            time.sleep(10)
    log = out / "armorlook.log"
    lines = log.read_text(encoding="utf-8", errors="replace").splitlines() if log.is_file() else []
    said = [s for s in lines if "ARMORLOOK " in s]
    print("\n".join(said))
    faults = [s for s in lines if "LogCalyx: Error:" in s or "Ensure condition failed" in s or "Fatal error" in s][:3]
    pictures = sorted(out.glob("*.png"))
    for path in pictures:
        head = path.read_bytes()[:24]
        if len(head) < 24 or struct.unpack(">II", head[16:24]) != SIZE:
            faults.append(f"{path.name} has the wrong size")
    done = next((s for s in said if " PASS " in s), None)
    if code or not done:
        faults.insert(0, f"the run did not finish, exit code {code}")
    elif not bones and int(done.rsplit("pictures=", 1)[1]) != len(pictures):
        faults.append(f"{len(pictures)} pictures were written, not as many as were taken")
    if bones and not (out / "bones.csv").is_file():
        faults.append("bones.csv is missing")
    if faults:
        raise SystemExit("Armour look failed:\n  " + "\n  ".join(faults) + f"\nSee {out}")
    print("Armour look done:", out)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--only", default="", help="parts, separated by commas")
    parser.add_argument("--bones", action="store_true", help="write poses instead of pictures")
    parser.add_argument("--patience", type=float, default=8, help="minutes to wait for a turn")
    chosen = parser.parse_args()
    run(chosen.only, chosen.bones, chosen.patience)
