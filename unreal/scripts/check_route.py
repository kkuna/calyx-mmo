"""Walk a scripted route in the game, using normal movement, to check the actual collision."""
import time
import argparse
import socket

from local_runtime import LocalRuntime, ROOT


def run(connected, foundry=False, headless=False, camp=False, paired_size=False):
    out = ROOT / "results" / time.strftime("route-%Y%m%d-%H%M%S")
    out.mkdir(parents=True, exist_ok=False)
    print("Report:", out, flush=True)
    url = "/Game/Calyx/Clearing"
    with LocalRuntime(out, drawn=int(not headless), plain=int(connected) + int(headless)) as rt:
        if connected:
            with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as test:
                test.bind(("127.0.0.1", rt.port))
            server = rt.start("server", [url, "-server", "-nullrhi", "-notracethreading", f"-port={rt.port}"])
            rt.until(lambda: server.poll() is not None or ("server", "udp", "127.0.0.1", rt.port) in rt.observed,
                     90, "Local server failed to start")
            if server.poll() is not None:
                raise RuntimeError(f"Server exit, see {out / 'server.log'}")
            url = f"127.0.0.1:{rt.port}"
        width, height = (960, 540) if paired_size else ((1600, 900) if camp else (1920, 1080))
        args = [
            url, "-game", "-RenderOffscreen", "-windowed", "-ForceRes",
            f"-ResX={width}", f"-ResY={height}", "-notracethreading", "-CalyxRouteShots=" + str(out),
            "-ExecCmds=t.MaxFPS 60,t.IdleWhenNotForeground 0",
        ]
        if headless:
            args = [url, "-game", "-nullrhi", "-CalyxWalkRoute", "-notracethreading",
                    "-ExecCmds=t.MaxFPS 60,t.IdleWhenNotForeground 0"]
        if foundry:
            args.append("-CalyxRouteFoundry")
        if camp:
            args.append("-CalyxRouteCamp")
        game = rt.start("route", args, render=not headless)
        rt.until(lambda: game.poll() is not None, (210 if foundry else 150) + (205 if camp else 0), f"Check {out / 'route.log'}")
    logs = [p.read_text(encoding="utf-8", errors="replace") for p in out.glob("*.log")]
    checks = [line for txt in logs for line in txt.splitlines() if "ROUTE " in line or "LogCalyx: Error:" in line]
    print("\n".join(checks[-10 if foundry else -5:]))
    errors = [line for txt in logs for line in txt.splitlines() if "LogCalyx: Error:" in line or "Ensure condition failed" in line]
    expected = ("gate", "fitting", "weaver", "meadow", "creek", "approach", "terrace", "awake")
    if foundry:
        expected = (*expected, "redrock")
    if camp:
        expected = (*expected, "lodge", "notices", "forge", "mechanic", "unload", "patrol")
    missing = [] if headless else [name for name in expected if not (out / (name + ".png")).is_file()]
    passed = any("ROUTE PASS" in s for s in checks)
    if camp and not headless:
        passed = passed and all(any("ROUTE cart " + event in s for s in checks) for event in ("unloading", "leaving"))
    bull_ok = (not foundry) or any("ROUTE saw replicated bull" in s for s in checks)
    if game.returncode or errors or missing or not passed or not bull_ok:
        raise SystemExit(
            f"Route failed. Code {game.returncode}, missing {missing}, bull_ok={bull_ok}, errors {errors[:2]}. Logs in {out}"
        )
    print("Verified route without rendering" if headless else "Verified all route captures", out)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--connected", action="store_true", help="Use an independent loopback server")
    parser.add_argument("--foundry", action="store_true",
                        help="Also ride the relay gate to Redrock Foundry, verify replicated bull, capture redrock.png, and return")
    parser.add_argument("--headless", action="store_true", help="Check the same movement, gear and relay rules without drawing frames")
    parser.add_argument("--camp", action="store_true", help="Approach the Lodge and smith, watch the road cart unload and depart when rendered")
    parser.add_argument("--paired-size", action="store_true", help="Capture at the 960x540 Play Together window size")
    args = parser.parse_args()
    run(args.connected, foundry=args.foundry, headless=args.headless, camp=args.camp, paired_size=args.paired_size)
