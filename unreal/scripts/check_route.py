"""Walk a scripted route in the game, using normal movement, to check the actual collision."""
import time
import argparse
import socket

from local_runtime import LocalRuntime, ROOT, PORT


def run(connected):
    out = ROOT / "results" / time.strftime("route-%Y%m%d-%H%M%S")
    out.mkdir(parents=True, exist_ok=False)
    print("Report:", out, flush=True)
    url = "/Game/Calyx/Clearing"
    with LocalRuntime(out) as rt:
        if connected:
            with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as test:
                test.bind(("127.0.0.1", PORT))
            server = rt.start("server", [url, "-server", "-nullrhi", "-notracethreading", f"-port={PORT}"])
            rt.until(lambda: server.poll() is not None or ("server","udp","127.0.0.1",PORT) in rt.observed,
                     90, "Local server failed to start")
            if server.poll() is not None:
                raise RuntimeError(f"Server exit, see {out / 'server.log'}")
            url = f"127.0.0.1:{PORT}"
        game = rt.start("route", [
            url, "-game", "-RenderOffscreen", "-windowed", "-ForceRes",
            "-ResX=1920", "-ResY=1080", "-notracethreading", "-CalyxRouteShots=" + str(out),
            "-ExecCmds=t.MaxFPS 60,t.IdleWhenNotForeground 0",
        ], render=True)
        rt.until(lambda: game.poll() is not None, 150, f"Check {out / 'route.log'}")
    logs = [p.read_text(encoding="utf-8", errors="replace") for p in out.glob("*.log")]
    checks = [line for txt in logs for line in txt.splitlines() if "ROUTE " in line or "LogCalyx: Error:" in line]
    print("\n".join(checks[-5:]))
    errors = [line for txt in logs for line in txt.splitlines() if "LogCalyx: Error:" in line or "Ensure condition failed" in line]
    expected = ("gate", "fitting", "weaver", "meadow", "creek", "approach", "terrace", "awake")
    missing = [name for name in expected if not (out / (name + ".png")).is_file()]
    if game.returncode or errors or missing or not any("ROUTE PASS" in s for s in checks):
        raise SystemExit(f"Route failed. Code {game.returncode}, missing {missing}, errors {errors[:2]}. Logs in {out}")
    print("Verified all route captures", out)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--connected", action="store_true", help="Use an independent loopback server")
    run(parser.parse_args().connected)
