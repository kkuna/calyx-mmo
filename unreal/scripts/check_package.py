"""Verify the staged loose Win64 Shipping client offscreen with loopback-only enforcement."""
import argparse
import ipaddress
import json
import socket
import struct
import subprocess
import sys
import time
from pathlib import Path

import psutil

from run_slots import DRAWN, Turn, memory_mib

ROOT = Path(__file__).resolve().parents[1]
STAGE = ROOT / "cache/staged/Windows"
EXE = STAGE / "Calyx.exe"
CLIENT = STAGE / "Calyx/Binaries/Win64/Calyx-Win64-Shipping.exe"
PNG_HEAD = b"\x89PNG\r\n\x1a\n"
PNG_TAIL = b"IEND\xaeB\x60\x82"


def is_loopback(ip):
    addr = ipaddress.ip_address(ip)
    if addr.is_loopback:
        return True
    return isinstance(addr, ipaddress.IPv6Address) and addr.ipv4_mapped is not None and addr.ipv4_mapped.is_loopback


def owned_tree(pid):
    try:
        root = psutil.Process(pid)
    except psutil.NoSuchProcess:
        return []
    procs = [root]
    try:
        procs.extend(root.children(recursive=True))
    except psutil.Error:
        pass
    return procs


def stop_owned(child):
    procs = owned_tree(child.pid)
    for proc in reversed(procs):
        try:
            if proc.is_running():
                proc.terminate()
        except psutil.Error:
            pass
    _, alive = psutil.wait_procs(procs, timeout=10)
    for proc in alive:
        try:
            proc.kill()
        except psutil.Error:
            pass
    psutil.wait_procs(alive, timeout=5)
    if child.poll() is None:
        try:
            child.wait(timeout=5)
        except subprocess.TimeoutExpired:
            child.kill()
            child.wait(timeout=5)


def check_sockets(pid, observed):
    for proc in owned_tree(pid):
        try:
            name = proc.name()
            conns = proc.net_connections(kind="inet")
        except psutil.Error:
            continue
        for conn in conns:
            if not conn.laddr:
                continue
            if conn.type == socket.SOCK_STREAM and conn.status != psutil.CONN_LISTEN:
                continue
            ip, port = conn.laddr
            kind = "udp" if conn.type == socket.SOCK_DGRAM else "tcp"
            rec = (name, proc.pid, kind, ip, port)
            observed.add(rec)
            if not is_loopback(ip):
                return rec
    return None


def verify(timeout, *, profiles=False):
    if memory_mib()[0] < 5450:
        raise SystemExit('Not enough free commit memory for a packaged render.')
    required = [
        EXE,
        CLIENT,
        STAGE / "Engine/Config/StagedBuild_Calyx.ini",
        STAGE / "Calyx/AssetRegistry.bin",
        STAGE / "Calyx/Config/Jobs.json",
        STAGE / "Calyx/Content/Calyx/Clearing.umap",
    ]
    # Slate loads files by name at runtime. Make sure all faces and licenses
    # travel with the game, including those first used by saved character names.
    type_dir = Path("Calyx/Content/Calyx/Type")
    noto = ("", "Coptic", "Armenian", "Hebrew", "Devanagari", "Georgian")
    faces = ["FiraSans-Regular.ttf", "FiraSans-SemiBold.ttf", "YsabeauSC-ExtraBold.ttf",
             "FiraSans-OFL.txt", "YsabeauSC-OFL.txt", "NotoSans-OFL.txt"]
    faces.extend(f"NotoSans{script}-Regular.ttf" for script in noto)
    required.extend(STAGE / type_dir / name for name in faces)
    local_props = Path("Calyx/Content/Hunt/LocalFab/Workshop")
    required.extend(STAGE / local_props / p.name for p in (ROOT / local_props).glob("*.uasset"))
    local_world = Path("Calyx/Content/Hunt/LocalFab/World")
    required.extend(STAGE / p.relative_to(ROOT) for p in (ROOT / local_world).rglob("*.uasset"))
    required.extend(STAGE / p.relative_to(ROOT) for p in (ROOT / "Calyx/Content/Hunt/LocalFab/Road").rglob("*.uasset"))
    required.extend(STAGE / p.relative_to(ROOT) for kind in ("LocalMotion", "LocalKits") for p in (ROOT / "Calyx/Content/Hunt" / kind).rglob("*.uasset"))
    # A runtime LoadObject by path can succeed in the editor and silently disappear
    # from the packaged game. Check the same manifest as the editor before launch.
    roots = {"Game": STAGE / "Calyx/Content", "Engine": STAGE / "Engine/Content"}
    for package in Path(__file__).with_name("required_assets.txt").read_text(encoding="utf-8").splitlines():
        mount, rel = package.lstrip("/").split("/", 1)
        required.append(roots[mount] / (rel + ".uasset"))
    missing = [str(p) for p in required if not p.is_file()]
    if missing:
        raise SystemExit(f"Staged Shipping client is incomplete. Missing: {', '.join(missing)}")

    for face in faces:
        if (STAGE / type_dir / face).read_bytes() != (ROOT / type_dir / face).read_bytes():
            raise SystemExit(f"Stale staged typeface or license: {face}")
    if (STAGE / "Calyx/Config/Jobs.json").read_bytes() != (ROOT / "Calyx/Config/Jobs.json").read_bytes():
        raise SystemExit("The staged job catalogue is stale. Stage the game again.")

    out = ROOT / "results" / time.strftime("package-%Y%m%d-%H%M%S")
    out.mkdir(parents=True, exist_ok=False)
    print("Report:", out, flush=True)
    frame = out / "opening.png"

    cmd = [
        str(EXE),
        "/Game/Calyx/Clearing",
        "-RenderOffscreen",
        "-windowed",
        "-ForceRes",
        "-ResX=1920",
        "-ResY=1080",
        "-NoSplash",
        "-unattended",
        "-NoCrashDialog",
        "-NoSendAnalytics",
        "-nosound",
        "-multihome=127.0.0.1",
        "-HuntPlayers=1",
        "-HuntShots=" + str(out),
        "-CalyxOpeningOnly",
    ]

    if profiles:
        cmd.append("-CalyxProfiles")

    si = subprocess.STARTUPINFO()
    si.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    si.wShowWindow = subprocess.SW_HIDE

    observed = set()
    checks = 0
    violation = None
    timed_out = False

    child = subprocess.Popen(
        cmd,
        cwd=EXE.parent,
        startupinfo=si,
        stdin=subprocess.DEVNULL,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
        creationflags=subprocess.CREATE_NO_WINDOW | subprocess.BELOW_NORMAL_PRIORITY_CLASS,
    )
    print("client", child.pid, flush=True)

    try:
        started = time.monotonic()
        deadline = started + timeout
        while True:
            checks += 1
            if memory_mib()[0] < 1152 or psutil.virtual_memory().available < 2.5 * 1024**3:
                raise SystemExit('Stopped capture to preserve Windows memory.')
            violation = check_sockets(child.pid, observed)
            if violation is not None:
                stop_owned(child)
                break
            if child.poll() is not None:
                break
            now = time.monotonic()
            if now >= deadline:
                timed_out = True
                stop_owned(child)
                break
            time.sleep(0.045 if now - started < 5 else 0.2)
    finally:
        if child.poll() is None:
            stop_owned(child)
        (out / "endpoints.json").write_text(
            json.dumps({"samples": checks, "bound": sorted(observed)}, indent=2),
            encoding="utf-8",
        )

    if violation is not None:
        raise SystemExit(f"Stopped staged client due to non-loopback listener: {violation}")
    if timed_out:
        raise SystemExit(f"Staged Shipping client capture timed out after {timeout}s. See {out}")
    if child.returncode != 0:
        raise SystemExit(f"Staged Shipping client exited with code {child.returncode}. See {out}")
    if not frame.is_file():
        raise SystemExit(f"Missing opening capture {frame}")
    data = frame.read_bytes()
    if not (data.startswith(PNG_HEAD) and data.endswith(PNG_TAIL)):
        raise SystemExit(f"Incomplete PNG capture {frame}")

    size = struct.unpack(">II", data[16:24])
    if size != (1920, 1080):
        raise SystemExit(f"Unexpected opening frame size {size}")
    print(f"Verified {len(required)} staged files and {checks} network samples")
    print(frame)
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--timeout", type=int, default=240, help="Verification timeout in seconds")
    parser.add_argument("--profiles", action="store_true", help="Show saved Seeker selection without opening any slot")
    args = parser.parse_args()
    if args.timeout < 30:
        parser.error("Timeout must be at least 30 seconds.")
    with Turn("check_package.py", alone=True, need=DRAWN):
        return verify(args.timeout, profiles=args.profiles)


if __name__ == "__main__":
    sys.exit(main())
