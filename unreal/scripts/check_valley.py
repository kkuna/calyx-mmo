"""Walk every road of the valley with the player's own movement and time it, or photograph the valley from a list of places.

    python scripts/check_valley.py            walks, without drawing, faster than real time. Prints the walking times for docs/09
    python scripts/check_valley.py --shots    stands at 18 places and saves what a player sees from each
"""
import argparse
import re
import time

from local_runtime import LocalRuntime, ROOT


def run(shots):
    out = ROOT / "results" / time.strftime(("valley-shots" if shots else "valley") + "-%Y%m%d-%H%M%S")
    out.mkdir(parents=True, exist_ok=False)
    print("Report:", out, flush=True)
    args = ["/Game/Calyx/Clearing", "-game", "-notracethreading"]
    if shots:
        args += ["-RenderOffscreen", "-windowed", "-ForceRes", "-ResX=1920", "-ResY=1080", "-CalyxValleyShots=" + str(out),
                 "-ExecCmds=t.MaxFPS 60,t.IdleWhenNotForeground 0"]
    else:
        # Every step is a sixtieth of a second of game time, as fast as the processor manages.
        args += ["-nullrhi", "-CalyxValleyWalk", "-CalyxAshStair", "-UseFixedTimeStep", "-FPS=60", "-ExecCmds=t.MaxFPS 0,t.IdleWhenNotForeground 0"]
    with LocalRuntime(out, drawn=int(shots), plain=int(not shots)) as rt:
        game = rt.start("valley", args, render=shots)
        rt.until(lambda: game.poll() is not None, 600, f"Check {out / 'valley.log'}")
    log = (out / "valley.log").read_text(encoding="utf-8", errors="replace")
    errors = [line for line in log.splitlines() if "LogCalyx: Error:" in line or "Ensure condition failed" in line]
    rows = re.findall(r'VALLEY arrived trip=(\w+) road="([^"]+)" at="([^"]+)" leg=(\d+)m/(\d+)s total=(\d+)m/(\d+)s z=(-?\d+)', log)
    for trip, road, at, leg, seconds, total, clock, z in rows:
        print(f"{trip:7} {road:16} to {at:18} {leg:>5} m {int(seconds) // 60}:{int(seconds) % 60:02d}   from the start {total:>5} m {int(clock) // 60}:{int(clock) % 60:02d}   at {z} m")
    print("\n".join(errors[:30] + [line for line in log.splitlines() if "VALLEY PASS" in line or "VALLEY FAIL" in line]))
    if game.returncode or errors or "VALLEY PASS" not in log:
        raise SystemExit(f"Valley check failed. See {out / 'valley.log'}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--shots", action="store_true")
    run(parser.parse_args().shots)
