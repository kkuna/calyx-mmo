"""Photograph a weapon of each quality on the Seeker: in hand, through a blow and on the back, mostly through the player's own camera.

python scripts/check_gear_looks.py                       the Arc-Spear at all four qualities, in about two minutes
python scripts/check_gear_looks.py --weapon HunterBow    another weapon: ShockMaul, PulseStaff or MenderStaff
python scripts/check_gear_looks.py --only Common,Epic    just these qualities
python scripts/check_gear_looks.py --weapon ShockMaulPace --only Common    one attack from beginning to end, and the skill bar after a skill

Each picture is taken only if the weapon shows the mesh and finish that CalyxGearLooks names for that quality. Needs that weapon's import.
The list of pictures for each weapon is in CalyxGearLookCheck.cpp. Uses a private game on this PC, no profile and no network.
Calyx.GearLook HunterBow Epic does the same to a weapon you carry in an editor build.
Pictures, a sheet of crops for each view and the log go to results/gearlooks-<time>-<weapon>. check_look_peers.py covers what friends see.
"""
import argparse
import re
import struct
import time

import psutil

from local_runtime import LocalRuntime, ROOT

LOOKS = ("Common", "Uncommon", "Rare", "Epic")
WEAPONS = ("ArcSpear", "HunterBow", "ShockMaul", "PulseStaff", "MenderStaff")
PACES = tuple(w + "Pace" for w in WEAPONS)


def players_game():
    """The player's own game comes first. It runs from cache/staged."""
    for p in psutil.process_iter(["name", "exe"]):
        if (p.info["name"] or "").lower().startswith("calyx") and "staged" in (p.info["exe"] or "").lower():
            return True
    return False


def sheets(out, only, shots):
    """One strip for each view, cropped to the Seeker at full size, so the qualities can be compared side by side."""
    from PIL import Image, ImageDraw
    for shot in shots:
        tiles = [Image.open(out / f"{shot}_{look.lower()}.png").convert("RGB") for look in only]
        w, h = tiles[0].size
        box = (w // 2 - h * 2 // 5, h // 8, w // 2 + h * 2 // 5, h) if shot.endswith("play") else (0, 0, w, h)
        tiles = [t.crop(box) for t in tiles]
        sheet = Image.new("RGB", (sum(t.width for t in tiles), tiles[0].height))
        for i, (tile, look) in enumerate(zip(tiles, only)):
            ImageDraw.Draw(tile).text((12, 10), look, fill="white", font_size=28)
            sheet.paste(tile, (i * tile.width, 0))
        sheet.thumbnail((2880, 2880))
        sheet.save(out / f"sheet_{shot}.png")


def run(weapon, only, size):
    if players_game():
        raise SystemExit("Calyx is open. Close it first.")
    out = ROOT / "results" / (time.strftime("gearlooks-%Y%m%d-%H%M%S-") + weapon.lower())
    out.mkdir(parents=True, exist_ok=False)
    print("Report:", out, flush=True)
    with LocalRuntime(out, drawn=1, plain=0) as rt:
        game = rt.start("gearlooks", [
            "/Game/Calyx/Clearing", "-game", "-RenderOffscreen", "-windowed", "-ForceRes", f"-ResX={size[0]}", f"-ResY={size[1]}",
            "-notracethreading", "-CalyxGearLooks=" + str(out), "-CalyxGearLookOf=" + weapon, "-CalyxGearLookOnly=" + ",".join(only),
            "-ExecCmds=t.MaxFPS 60,t.IdleWhenNotForeground 0",
        ], render=True)
        rt.until(lambda: game.poll() is not None, 480, f"Check {out / 'gearlooks.log'}")
    log = out / "gearlooks.log"
    lines = log.read_text(encoding="utf-8", errors="replace").splitlines() if log.is_file() else []
    print("\n".join(s for s in lines if "GEARLOOK " in s))
    faults = [s for s in lines if "LogCalyx: Error:" in s or "Ensure condition failed" in s or "Fatal error" in s][:3]
    shots = next((re.split(r"GEARLOOK shots ", s)[1].strip().split(",") for s in lines if "GEARLOOK shots " in s), [])
    for look in only:
        for shot in shots:
            path = out / f"{shot}_{look.lower()}.png"
            head = path.read_bytes()[:24] if path.is_file() else b""
            if len(head) < 24 or struct.unpack(">II", head[16:24]) != size:
                faults.append(f"{path.name} is missing or the wrong size")
    if game.returncode or not any("GEARLOOK PASS" in s for s in lines):
        faults.insert(0, f"the run did not finish, exit code {game.returncode}")
    if faults:
        raise SystemExit("Gear looks failed:\n  " + "\n  ".join(faults) + f"\nSee {out}")
    sheets(out, only, shots)
    print("Gear looks photographed:", out)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--weapon", default=WEAPONS[0], choices=WEAPONS + PACES)
    parser.add_argument("--only", default=",".join(LOOKS), help="looks to photograph, separated by commas")
    parser.add_argument("--size", default="1600x900")
    chosen = parser.parse_args()
    wanted = [s for s in chosen.only.split(",") if s]
    if not wanted or any(s not in LOOKS for s in wanted):
        raise SystemExit("Looks are " + ", ".join(LOOKS))
    run(chosen.weapon, wanted, tuple(int(n) for n in chosen.size.split("x")))
