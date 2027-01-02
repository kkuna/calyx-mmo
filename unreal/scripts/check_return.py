"""Two desktop guests verifying fitting, mid-fight reconnect entitlement, mantle claim, and Home reset.

It is about coming back, not about the fight, so the second guest finishes the Hound with five times the damage from the debug menu."""
import argparse
import socket
import time

from local_runtime import ROOT, LocalRuntime


def run(lag=50):
    out = ROOT / "results" / time.strftime("return-%Y%m%d-%H%M%S")
    out.mkdir(parents=True, exist_ok=False)
    print("Report:", out, flush=True)

    base = [
        "-nullrhi",
        "-notracethreading",
        "-ExecCmds=t.MaxFPS 30,t.IdleWhenNotForeground 0",
        "-CalyxLocalGuests",
    ]
    if lag:
        base.append(f"-PktLag={lag}")
        print(f"Simulated lag: {lag} ms outgoing on each side", flush=True)

    with LocalRuntime(out, drawn=0, plain=3) as rt:
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
            probe.bind(("127.0.0.1", rt.port))

        server = rt.start("server", ["/Game/Calyx/Clearing", "-server", "-CalyxDebug", f"-port={rt.port}", *base])
        rt.until(
            lambda: server.poll() is not None or ("server", "udp", "127.0.0.1", rt.port) in rt.observed,
            60,
            "No loopback server",
        )
        if server.poll() is not None:
            raise RuntimeError(f"Server stopped early. Check {out / 'server.log'}")

        players = [
            (role, rt.start(f"return{role}", [f"127.0.0.1:{rt.port}", "-game", f"-CalyxReturnCheck={role}", *base]))
            for role in (1, 2)
        ]

        def done():
            if server.poll() is not None:
                return True
            if all(proc.poll() is not None for _, proc in players):
                return True
            for role, proc in players:
                if proc.poll() is not None:
                    log_path = out / f"return{role}.log"
                    if proc.returncode != 0 or not log_path.exists():
                        return True
                    if "RETURNCHECK FAIL" in log_path.read_text(encoding="utf-8", errors="replace"):
                        return True
            return False

        rt.until(done, 140, f"Return check did not finish in time, check {out}")
        complete = server.poll() is None and all(proc.poll() == 0 for _, proc in players)

    checks = {}
    for path in sorted(out.glob("*.log")):
        text = path.read_text(encoding="utf-8", errors="replace")
        for line in text.splitlines():
            if any(
                key in line
                for key in (
                    "RETURNCHECK ",
                    "Guest away",
                    "Guest resumed",
                    "Guest reservation expired",
                    "LogCalyx: Error",
                    "Ensure condition failed",
                    "Fatal error:",
                )
            ):
                print(path.stem, line.split("LogCalyx: ")[-1], flush=True)
        if path.stem == "server":
            passed = ("Guest away" in text) and ("Guest resumed" in text) and ("Guest reservation expired" not in text)
        else:
            passed = "RETURNCHECK PASS" in text
        if any(bad in text for bad in ("Ensure condition failed", "LogCalyx: Error", "RETURNCHECK FAIL", "Fatal error:")):
            passed = False
        checks[path.stem] = passed

    if not complete or len(checks) != 3 or not all(checks.values()):
        raise SystemExit(f"Return check failed. Complete={complete} Results={checks}. See {out}")
    print("Shared two-guest return entitlement check passed:", out, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--lag", type=int, default=50, help="Milliseconds of simulated delay each way")
    run(lag=parser.parse_args().lag)
