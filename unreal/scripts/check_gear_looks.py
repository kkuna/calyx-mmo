"""Photograph the trial Arc-Spear looks on the Seeker, beside the spear the game has now.

python scripts/check_gear_looks.py                    the present spear and all three looks, nine pictures of each
python scripts/check_gear_looks.py --only Now,Epic    just these

Needs ArcSpear's meshes (spearlooks_import.py). Uses a private game on this PC, no profile and no network. Calyx.SpearLook Epic
puts a look on your own spear in an editor build. Pictures and the log go to results/gearlooks-<time>.
"""
import argparse
import struct
import time

import psutil

from local_runtime import LocalRuntime, ROOT

LOOKS = ("Now", "Common", "Rare", "Epic")
SHOTS = ("held_play", "held_front", "held_side", "held_whole", "held_head", "thrust_play", "thrust_side", "back_play", "back_close")


def players_game():
    """The player's own game comes first. It runs from cache/staged."""
    for p in psutil.process_iter(["name", "exe"]):
        if (p.info["name"] or "").lower().startswith("calyx") and "staged" in (p.info["exe"] or "").lower():
            return True
    return False


def run(only, size):
    if players_game():
        raise SystemExit("Calyx is open. Close it first.")
    out = ROOT / "results" / time.strftime("gearlooks-%Y%m%d-%H%M%S")
    out.mkdir(parents=True, exist_ok=False)
    print("Report:", out, flush=True)
    with LocalRuntime(out) as rt:
        game = rt.start("gearlooks", [
            "/Game/Calyx/Clearing", "-game", "-RenderOffscreen", "-windowed", "-ForceRes", f"-ResX={size[0]}", f"-ResY={size[1]}",
            "-notracethreading", "-CalyxGearLooks=" + str(out), "-CalyxGearLookOnly=" + ",".join(only),
            "-ExecCmds=t.MaxFPS 60,t.IdleWhenNotForeground 0",
        ], render=True)
        rt.until(lambda: game.poll() is not None, 480, f"Check {out / 'gearlooks.log'}")
    log = out / "gearlooks.log"
    lines = log.read_text(encoding="utf-8", errors="replace").splitlines() if log.is_file() else []
    print("\n".join(s for s in lines if "GEARLOOK " in s))
    faults = [s for s in lines if "LogCalyx: Error:" in s or "Ensure condition failed" in s or "Fatal error" in s][:3]
    for look in only:
        for shot in SHOTS:
            path = out / f"{shot}_{look.lower()}.png"
            head = path.read_bytes()[:24] if path.is_file() else b""
            if len(head) < 24 or struct.unpack(">II", head[16:24]) != size:
                faults.append(f"{path.name} is missing or the wrong size")
    if game.returncode or not any("GEARLOOK PASS" in s for s in lines):
        faults.insert(0, f"the run did not finish, exit code {game.returncode}")
    if faults:
        raise SystemExit("Gear looks failed:\n  " + "\n  ".join(faults) + f"\nSee {out}")
    print("Gear looks photographed:", out)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--only", default=",".join(LOOKS), help="looks to photograph, separated by commas")
    parser.add_argument("--size", default="1600x900")
    chosen = parser.parse_args()
    wanted = [s for s in chosen.only.split(",") if s]
    if not wanted or any(s not in LOOKS for s in wanted):
        raise SystemExit("Looks are " + ", ".join(LOOKS))
    run(wanted, tuple(int(n) for n in chosen.size.split("x")))
