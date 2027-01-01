"""Three desktop clients on one local world verifying private party invitations, isolation, reconnect, and leave."""
import argparse
import socket
import time

from local_runtime import ROOT, LocalRuntime


def run(lag=50, grouped=False):
    out = ROOT / "results" / time.strftime("party-%Y%m%d-%H%M%S")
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

    with LocalRuntime(out, drawn=0, plain=3 if grouped else 4) as rt:
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
            probe.bind(("127.0.0.1", rt.port))

        server = rt.start("server", ["/Game/Calyx/Clearing", "-server", f"-port={rt.port}", *base])
        rt.until(
            lambda: server.poll() is not None or ("server", "udp", "127.0.0.1", rt.port) in rt.observed,
            60,
            "No loopback server",
        )
        if server.poll() is not None:
            raise RuntimeError(f"Server stopped early. Check {out / 'server.log'}")

        # Optionally put the leader and the observer in separate client worlds on one process.
        # The member who disconnects still has an independent process and connection.
        players = []
        for role in ((1, 2) if grouped else (1, 2, 3)):
            flags = ["-CalyxPartyObserver", f"-HuntPort={rt.port}"] if grouped and role == 1 else []
            args = [f"127.0.0.1:{rt.port}", "-game", f"-CalyxPartyCheck={role}", *flags, *base]
            players.append((role, rt.start(f"party{role}", args)))

        def done():
            if server.poll() is not None:
                return True
            if all(proc.poll() is not None for _, proc in players):
                return True
            for role, proc in players:
                if proc.poll() is not None:
                    log_path = out / f"party{role}.log"
                    if proc.returncode != 0 or not log_path.exists():
                        return True
                    if "PARTYCHECK FAIL" in log_path.read_text(encoding="utf-8", errors="replace"):
                        return True
            return False

        rt.until(done, 110, f"Party check did not finish in time, check {out}")
        complete = server.poll() is None and all(proc.poll() == 0 for _, proc in players)

    checks = {}
    for path in sorted(out.glob("*.log")):
        text = path.read_text(encoding="utf-8", errors="replace")
        for line in text.splitlines():
            if any(
                key in line
                for key in (
                    "PARTYCHECK ",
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
        elif path.stem in {"party1", "party2", "party3"}:
            roles = (1, 3) if grouped and path.stem == "party1" else (int(path.stem.removeprefix("party")),)
            passed = all(f"PARTYCHECK PASS role={role} " in text for role in roles)
        else:
            passed = False
        if any(bad in text for bad in ("Ensure condition failed", "LogCalyx: Error", "PARTYCHECK FAIL", "Fatal error:")):
            passed = False
        checks[path.stem] = passed

    expected = {"server", "party1", "party2"}
    if not grouped:
        expected.add("party3")
    if not complete or set(checks) != expected or not all(checks.values()):
        raise SystemExit(f"Party check failed. Complete={complete} Results={checks}. See {out}")
    print("Shared private party check passed:", out, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--lag", type=int, default=50, help="Milliseconds of simulated delay each way")
    parser.add_argument("--grouped", action="store_true", help="Share a process for leader and observer, keeping the reconnecting client separate")
    args = parser.parse_args()
    run(lag=args.lag, grouped=args.grouped)
