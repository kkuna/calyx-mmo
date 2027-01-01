"""Two desktop clients on one local server exercising Part 3 combat on the shared Training Automaton."""
import argparse
import socket
import time

from local_runtime import ROOT, LocalRuntime

EXPECTED_SHOTS = ("spear_guard", "dome_pulse", "bow_draw", "dummy_down")


def run(lag=50, render=False):
    out = ROOT / "results" / time.strftime("combat-%Y%m%d-%H%M%S")
    out.mkdir(parents=True, exist_ok=False)
    print("Report:", out, flush=True)

    headless = [
        "-nullrhi",
        "-notracethreading",
        "-ExecCmds=t.MaxFPS 30,t.IdleWhenNotForeground 0",
        "-CalyxLocalGuests",
    ]
    rendered = [
        "-RenderOffscreen",
        "-windowed",
        "-ForceRes",
        "-ResX=1920",
        "-ResY=1080",
        "-notracethreading",
        f"-CalyxCombatShots={out}",
        "-ExecCmds=t.MaxFPS 60,t.IdleWhenNotForeground 0",
        "-CalyxLocalGuests",
    ]
    if lag:
        headless.append(f"-PktLag={lag}")
        rendered.append(f"-PktLag={lag}")
        print(f"Simulated lag: {lag} ms outgoing on each side", flush=True)
    if render:
        print("Render capture enabled on combat1 (1920x1080 offscreen)", flush=True)

    with LocalRuntime(out, drawn=int(render), plain=3 - int(render)) as rt:
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
            probe.bind(("127.0.0.1", rt.port))

        server = rt.start("server", ["/Game/Calyx/Clearing", "-server", f"-port={rt.port}", *headless])
        rt.until(
            lambda: server.poll() is not None or ("server", "udp", "127.0.0.1", rt.port) in rt.observed,
            60,
            "No loopback server",
        )
        if server.poll() is not None:
            raise RuntimeError(f"Server stopped early. Check {out / 'server.log'}")

        c1_args = [f"127.0.0.1:{rt.port}", "-game", "-CalyxCombatCheck=1", *(rendered if render else headless)]
        c2_args = [f"127.0.0.1:{rt.port}", "-game", "-CalyxCombatCheck=2", *headless]

        # Start rendered client first when --render is enabled so mixed loading stays ahead of partner sync.
        p1 = rt.start("combat1", c1_args, render=render)
        p2 = rt.start("combat2", c2_args, render=False)
        players = [(1, p1), (2, p2)]

        def done():
            if server.poll() is not None:
                return True
            if all(p.poll() is not None for _, p in players):
                return True
            for role, proc in players:
                if proc.poll() is not None:
                    log_path = out / f"combat{role}.log"
                    if proc.returncode != 0 or not log_path.exists():
                        return True
                    if "COMBATCHECK FAIL" in log_path.read_text(encoding="utf-8", errors="replace"):
                        return True
            return False

        rt.until(done, 195 if render else 115, f"Combat check did not finish in time, check {out}")
        complete = server.poll() is None and all(p.poll() == 0 for _, p in players)

    checks = {}
    for path in sorted(out.glob("*.log")):
        text = path.read_text(encoding="utf-8", errors="replace")
        for line in text.splitlines():
            if any(k in line for k in ("COMBATCHECK ", "LogCalyx: Error", "Ensure condition failed", "Fatal error:")):
                print(path.stem, line.split("LogCalyx: ")[-1], flush=True)
        passed = True if path.stem == "server" else ("COMBATCHECK PASS" in text)
        if any(bad in text for bad in ("Ensure condition failed", "LogCalyx: Error", "COMBATCHECK FAIL", "Fatal error:")):
            passed = False
        checks[path.stem] = passed

    missing_shots = []
    if render:
        for name in EXPECTED_SHOTS:
            png = out / f"{name}.png"
            if not png.is_file() or png.stat().st_size == 0:
                missing_shots.append(f"{name}.png")

    if not complete or len(checks) != 3 or not all(checks.values()) or missing_shots:
        raise SystemExit(
            f"Combat check failed. Complete={complete} Results={checks} MissingShots={missing_shots}. See {out}"
        )
    print("Shared two-client combat check passed:", out, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--lag", type=int, default=50, help="Milliseconds of simulated delay each way")
    parser.add_argument("--render", action="store_true", help="Capture 1920x1080 offscreen PNGs on client 1")
    opts = parser.parse_args()
    run(lag=opts.lag, render=opts.render)
