"""Build and exercise the Reach's navigation mesh in a headless authority world."""
import argparse
import json
import socket
import time

from local_runtime import LocalRuntime, ROOT


def started(log):
    """Seconds from the first line of the log to the engine being up and to navigation being ready."""
    def at(line):
        try:
            return time.mktime(time.strptime(line[1:20], "%Y.%m.%d-%H.%M.%S")) + int(line[21:24]) / 1000
        except ValueError:
            return None
    lines = [(at(line), line) for line in log.splitlines()]
    lines = [(t, line) for t, line in lines if t]
    first = lines[0][0] if lines else 0
    when = lambda text: next((round(t - first, 1) for t, line in lines if text in line), None)
    return {"engineUp": when("Engine is initialized"), "worldUp": when("Bringing up level for play"), "navigationReady": when("ready-made tiles over")}


def run(bake=False):
    out = ROOT / "results" / time.strftime(("navbake" if bake else "navigation") + "-%Y%m%d-%H%M%S")
    out.mkdir(parents=True, exist_ok=False)
    print("Report:", out, flush=True)
    with LocalRuntime(out, writes=bake, drawn=0, plain=1) as rt:
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
            probe.bind(("127.0.0.1", rt.port))
        server = rt.start("server", [
            "/Game/Calyx/Clearing", "-server", f"-port={rt.port}", "-nullrhi",
            "-notracethreading", "-CalyxNavBake" if bake else "-CalyxNavCheck", "-CalyxNavCheckExit",
            # The game gathers one tile's geometry per tick, to stay smooth. Nobody plays during a bake, so it may take many.
            *(["-ini:Engine:[/Script/NavigationSystem.RecastNavMesh]:bDoFullyAsyncNavDataGathering=False,"
               "[/Script/NavigationSystem.RecastNavMesh]:MaxSimultaneousTileGenerationJobsCount=24,"
               "[/Script/OnlineSubsystemUtils.IpNetDriver]:NetServerMaxTickRate=120"] if bake else []),
        ])
        rt.until(lambda: server.poll() is not None, 1700 if bake else 90, f"No navigation result, see {out / 'server.log'}")

    log = (out / "server.log").read_text(encoding="utf-8", errors="replace")
    errors = ("Ensure condition failed", "Fatal error:", "LogCalyx: Error:", "NAVCHECK FAIL",
              "LogNavigation: Error:", "LogNavigationSystem: Error:", "tile limit reached")
    lines = [line for line in log.splitlines() if "NAVCHECK" in line or "NAVBAKE" in line or "ReachNavigation:" in line
             or any(term in line for term in errors)]
    print("\n".join(lines))
    print("Seconds to", json.dumps(started(log)), "peak private MiB", json.loads((out / "memory.json").read_text())["peakPrivateMiB"])
    wanted = "NAVBAKE DONE" if bake else "NAVCHECK PASS tiles="
    if server.returncode or wanted not in log or any(term in log for term in errors):
        raise SystemExit(f"Navigation {'bake' if bake else 'check'} failed. See {out / 'server.log'}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bake", action="store_true", help="Build the navigation of the whole valley and save it. Needed after "
                        "scripts/valley_ground.py, or after moving anything solid outside the first region. Takes under a minute")
    run(parser.parse_args().bake)
