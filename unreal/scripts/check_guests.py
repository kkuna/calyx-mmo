"""Three quiet clients on one local world. Only one player briefly leaves that world."""
import argparse
import socket
import time

from local_runtime import ROOT, LocalRuntime


def run(lag=50):
    out = ROOT / "results" / time.strftime("guests-%Y%m%d-%H%M%S")
    out.mkdir(parents=True, exist_ok=False)
    print("Report:", out, flush=True)
    base = ["-nullrhi", "-notracethreading", "-ExecCmds=t.MaxFPS 30,t.IdleWhenNotForeground 0", "-CalyxLocalGuests"]
    if lag:
        base.append(f"-PktLag={lag}")
        print(f"Simulated lag: {lag} ms outgoing on each side")
    with LocalRuntime(out, drawn=0, plain=4) as rt:
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
            probe.bind(("127.0.0.1", rt.port))
        server = rt.start("server", ["/Game/Calyx/Clearing", "-server", f"-port={rt.port}", *base])
        rt.until(lambda: server.poll() is not None or ("server","udp","127.0.0.1",rt.port) in rt.observed,
                 60, "No loopback server")
        if server.poll() is not None:
            raise RuntimeError(f"Server stopped. Check {out / 'server.log'}")
        players = [rt.start(f"guest{i}", [f"127.0.0.1:{rt.port}", "-game", f"-CalyxGuestCheck={i}", *base])
                   for i in (1, 2, 3)]

        def done():
            if server.poll() is not None:
                return True
            if all(p.poll() is not None for p in players):
                return True
            for i, p in enumerate(players, 1):
                if p.poll() is not None:
                    path = out / f"guest{i}.log"
                    if p.returncode != 0 or not path.exists() or "GUESTCHECK FAIL" in path.read_text(errors="replace"):
                        return True
            return False
        rt.until(done, 85, f"Client did not finish, check {out}")
        complete = server.poll() is None and all(p.poll() == 0 for p in players)
    checks = {}
    for path in sorted(out.glob("*.log")):
        log = path.read_text(encoding="utf-8", errors="replace")
        for line in log.splitlines():
            if "GUESTCHECK " in line or "Guest resumed" in line or "Guest away" in line or "LogCalyx: Error" in line:
                print(path.stem, line.split("LogCalyx: ")[-1])
        checks[path.stem] = ("Guest resumed" in log if path.stem == "server" else "GUESTCHECK PASS" in log)
        if any(s in log for s in ("Ensure condition failed", "LogCalyx: Error", "GUESTCHECK FAIL", "Fatal error:")):
            checks[path.stem] = False
    if not complete or len(checks) != 4 or not all(checks.values()):
        raise SystemExit(f"Guest check failed. Results {checks}. See {out}")
    print("Shared guest check passed")


if __name__ == "__main__":
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument("--lag", type=int, default=50, help="Milliseconds of simulated delay each way")
    run(args.parse_args().lag)
