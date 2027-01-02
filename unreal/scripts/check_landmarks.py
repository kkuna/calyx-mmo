"""Walk over, under and through the built landmarks with the player's own movement, or photograph them with the player's camera.

    python scripts/check_landmarks.py                walks, without drawing, faster than real time
    python scripts/check_landmarks.py --shots        stands at 33 places, some of them on the deck, and saves what a player sees
    python scripts/check_landmarks.py --shots gate   only the views with this in their name
    python scripts/check_landmarks.py --shots oldroad --plain   as on a PC without the scans of art/README.md
"""
import argparse
import time

from local_runtime import LocalRuntime, ROOT


def run(shots, plain=False):
    out = ROOT / "results" / time.strftime(("landmark-shots" if shots is not None else "landmarks") + "-%Y%m%d-%H%M%S")
    out.mkdir(parents=True, exist_ok=False)
    print("Report:", out, flush=True)
    args = ["/Game/Calyx/Clearing", "-game", "-notracethreading"]
    if shots is not None:
        args += ["-RenderOffscreen", "-windowed", "-ForceRes", "-ResX=1920", "-ResY=1080", "-CalyxLandmarkShots=" + str(out),
                 "-ExecCmds=t.MaxFPS 60,t.IdleWhenNotForeground 0"] + (["-CalyxLandmarkOnly=" + shots] if shots else [])
    else:
        # Every step is a sixtieth of a second of game time, as fast as the processor manages.
        args += ["-nullrhi", "-CalyxLandmarkWalk", "-UseFixedTimeStep", "-FPS=60", "-ExecCmds=t.MaxFPS 0,t.IdleWhenNotForeground 0"]
    if plain:
        args.append("-CalyxNoScans")
    drawn = int(shots is not None)
    with LocalRuntime(out, drawn=drawn, plain=1 - drawn) as rt:
        game = rt.start("landmarks", args, render=bool(drawn))
        rt.until(lambda: game.poll() is not None, 400, f"Check {out / 'landmarks.log'}")
    log = (out / "landmarks.log").read_text(encoding="utf-8", errors="replace")
    errors = [line for line in log.splitlines() if "LogCalyx: Error:" in line or "Ensure condition failed" in line or "missing usage flag" in line]
    print("\n".join(line.split("LogCalyx: ", 1)[-1] for line in log.splitlines() if "LANDMARK " in line or line in errors))
    if game.returncode or errors or "LANDMARK PASS" not in log:
        raise SystemExit(f"Landmark check failed. See {out / 'landmarks.log'}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--shots", nargs="?", const="", metavar="NAME")
    parser.add_argument("--plain", action="store_true", help="draw nothing that is kept out of Git")
    options = parser.parse_args()
    run(options.shots, options.plain)
