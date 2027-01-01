"""Measure frame cost at the player's resolution, comparing graphics settings inside one session.

Runs a private Shipping build in cache/perfstage with its own settings and its own cooked content, so neither the
packaged game nor the player's files are touched. Content changed: --cook. Code changed: --build. Either waits its turn.
Package the game normally afterwards: the profiler is only ever compiled into the private copy. See design/performance.md.
"""
import argparse
import configparser
import ctypes
from ctypes import wintypes
import os
import re
import shutil
import subprocess
import time

import psutil

from local_runtime import CACHE, LocalRuntime, ROOT

# Inside the west gate looking down the lane, the hunting ground and the highway past the ford. Then the rest of the Reach: the herd in
# the Sower Fields from the meadow path, the overpass from the High road, the head of the lake, the whole valley from Surveyor's Hill,
# and the Aqueduct Gate from the East road.
PLACES = {"town": "-1300,-2250,-1", "arena": "-1000,0,0", "west": "-4200,-300,180", "fields": "-15800,8500,130", "overpass": "-19500,-4800,-138",
          "lake": "6200,16500,66", "hill": "13000,-11700,143", "gate": "26200,1400,14"}
STAGE, COOKED, STAGED = CACHE / "perfstage", CACHE / "perfcook", CACHE / "staged/Windows"
SHIP = "Calyx/Binaries/Win64/Calyx-Win64-Shipping.exe"


def views(text):
    """Names stand for places, with the camera moving after a colon: "town;arena:move". Coordinates work too."""
    out = []
    for one in text.split(";"):
        name, _, mode = one.partition(":")
        out.append(one if "@" in one else f"{name}{'-' + mode if mode else ''}@{PLACES[name]}{',' + mode if mode else ''}")
    return ";".join(out)


class Neighbours:
    """What the rest of the PC was doing. Its load shows up as spikes that are not the game's."""

    def __init__(self, own):
        self.own, self.seen, self.samples, self.last = own, {}, [], 0.0

    def sample(self):
        passed = time.monotonic() - self.last
        if passed < 1:
            return
        self.last, busy = time.monotonic(), {}
        for p in psutil.process_iter(["pid", "name", "create_time"]):
            try:
                spent = sum(p.cpu_times()[:2])
            except psutil.Error:
                continue
            key = (p.info["pid"], p.info["create_time"])
            used = spent - self.seen.get(key, 0 if p.info["create_time"] > time.time() - 2 else spent)
            self.seen[key] = spent
            if p.info["pid"] not in (0, 4, self.own, os.getpid()) and used > 0:
                busy[p.info["name"]] = busy.get(p.info["name"], 0) + used / passed
        self.samples.append((time.strftime("%H:%M:%S"), sum(busy.values()), max(busy, key=busy.get) if busy else ""))

    def report(self):
        loud = [s for s in self.samples if s[1] > 2]
        print(f"Other programs used {sum(s[1] for s in self.samples) / max(len(self.samples), 1):.1f} cores on average.")
        if loud:
            print(f"WARNING: over 2 cores during {len(loud)} of {len(self.samples)} seconds, {loud[0][0]} to {loud[-1][0]}, mostly "
                  f"{', '.join(sorted({s[2] for s in loud}))}. Do not trust p99 and hitches here.")


def quiet(seconds=4):
    """Spikes only mean something while nothing else is busy, so ask for a few calm seconds first."""
    watch = Neighbours(0)
    for _ in range(seconds + 1):
        watch.sample()
        time.sleep(1.05)
    loud = [s for s in watch.samples if s[1] > 2]
    if loud:
        raise RuntimeError(f"{loud[-1][2]} is using {loud[-1][1]:.0f} cores.")


def processes(names):
    return [p for p in psutil.process_iter(["name", "exe"]) if p.info["name"] in names]


def playing(others=True):
    """The player has the packaged game open, or another game made with Unreal. Either shares the graphics card."""
    if others and any(p.info["name"].endswith("-Win64-Shipping.exe") and not p.info["name"].startswith("Calyx")
           for p in psutil.process_iter(["name"]) if p.info["name"]):
        return True
    return any(p.info["exe"] and os.path.normcase(p.info["exe"]).startswith(os.path.normcase(str(STAGED)))
               for p in processes({"Calyx-Win64-Shipping.exe", "Calyx.exe"}))


def patiently(action, minutes, measuring=True, alongside=False):
    """One Unreal process, one import and one game at a time on this PC. Ask again once a minute."""
    deadline = time.monotonic() + minutes * 60
    while True:
        try:
            if not alongside and playing(measuring):
                raise RuntimeError("The player has Calyx or another game open.")
            return action()
        except RuntimeError as busy:
            for empty in (ROOT / "results").glob("perf-*"):  # the lock was taken before anything was written
                if empty.is_dir() and not any(empty.iterdir()):
                    empty.rmdir()
            if time.monotonic() > deadline:
                raise
            print(time.strftime("%H:%M:%S"), busy, "Waiting.", flush=True)
            time.sleep(60)


def link(a, b):
    """A hard link, replacing any older one. Never write through an old link: the packaged game shares it."""
    if os.path.exists(b):
        if os.path.samefile(a, b):
            return
        os.unlink(b)
    os.link(a, b)


def stage():
    for content in ("Calyx/Content", "Engine/Content"):
        shutil.rmtree(STAGE / content, ignore_errors=True)
    skip = shutil.ignore_patterns("*.exe", "Saved", "Metadata", "Config")
    if COOKED.is_dir():
        shutil.copytree(COOKED, STAGE, copy_function=link, dirs_exist_ok=True, ignore=skip)
    shutil.copytree(STAGED, STAGE, copy_function=lambda a, b: os.path.exists(b) or os.link(a, b), dirs_exist_ok=True,
                    ignore=shutil.ignore_patterns("*.exe", "Saved"))
    for file in (ROOT / "Calyx/Config").iterdir():
        target = STAGE / "Calyx/Config" / file.name
        target.unlink(missing_ok=True)
        shutil.copy2(file, target)
    for file in (ROOT / "Calyx/Content/Hunt/Valley").glob("Valley*.*"):  # read as they are, so the cook does not bring them
        target = STAGE / "Calyx/Content/Hunt/Valley" / file.name
        target.parent.mkdir(parents=True, exist_ok=True)
        target.unlink(missing_ok=True)
        shutil.copy2(file, target)
    return STAGE / SHIP


def cook():
    """Cook the current content into a private folder. Only what changed is cooked again."""
    out = ROOT / "results" / time.strftime("perf-cook-%Y%m%d-%H%M%S")
    with LocalRuntime(out) as rt:
        child = rt.start("cook", ["-run=Cook", "-TargetPlatform=Windows", "-Map=/Game/Calyx/Clearing", "-SkipZenStore",
                                  "-Unversioned", "-fileopenlog", "-cookprocesscount=1", "-nullrhi", "-notracethreading",
                                  "-LiveCoding=0", "-UDPMESSAGING_TRANSPORT_ENABLE=0", f"-OutputDir={COOKED}"])
        rt.until(lambda: child.poll() is not None, 1800, f"The cook timed out. See {out}")
    if child.returncode:
        raise SystemExit(f"The cook failed. See {out / 'cook.log'}")


def build():
    """Turn the profiler on for one Shipping build, keep that exe in the private stage, and turn it off again."""
    source = ROOT / "Calyx/Source/Calyx/CalyxPerfCheck.cpp"
    clean = source.read_bytes()
    flag = b"#define CALYX_PERF_IN_SHIPPING "
    assert clean.count(flag + b"0") == 1
    ship, kept = ROOT / SHIP, CACHE / "ship-before-perf.exe"
    if ship.exists():
        shutil.copy2(ship, kept)
    try:
        source.write_bytes(clean.replace(flag + b"0", flag + b"1"))
        with (CACHE / "build-perf.log").open("w") as log:
            code = subprocess.run(["powershell", "-NoProfile", "-File", str(ROOT / "scripts/build.ps1"), "-Target", "Calyx",
                                   "-Config", "Shipping", "-MaxJobs", "5"], stdout=log, stderr=log).returncode
    finally:
        source.write_bytes(clean)
    if code:
        text = (CACHE / "build-perf.log").read_text(errors="replace")
        if "local Calyx trial is running" in " ".join(text.split()):
            raise RuntimeError("Another Calyx editor session is open.")
        raise SystemExit(f"The build failed. See {CACHE / 'build-perf.log'}")
    exe = STAGE / SHIP
    exe.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(ship, exe)
    ship.unlink()  # never leave a measuring build where the packaging script would stage it
    if kept.exists():
        kept.replace(ship)


def run(places, sets, size, seconds, shots, read, extra, kept="", alongside=False):
    out = ROOT / "results" / time.strftime("perf-%Y%m%d-%H%M%S")
    steps = (places.count(";") + 1) * (sets.count(";") + 1)
    with LocalRuntime(out) as rt:
        rt.check_memory(3400)
        exe = CACHE / kept / SHIP if kept else stage()
        game = rt.children["perf"] = subprocess.Popen([
            str(exe), "/Game/Calyx/Clearing", "-RenderOffscreen", "-windowed", "-ForceRes",
            f"-ResX={size[0]}", f"-ResY={size[1]}", "-HuntPlayers=1", "-CalyxPerf", "-nosound", "-NoSplash",
            "-unattended", "-NoCrashDialog", "-NoSendAnalytics", "-multihome=127.0.0.1",
            f"-UserDir={STAGE / 'User'}", f"-CalyxPerfOut={out / 'perf.log'}", f"-CalyxPerfSeconds={seconds}",
            f"-CalyxPerfViews={places}", f"-CalyxPerfSets={sets}", *([f"-CalyxPerfShots={out}"] if shots else []),
            *([f"-CalyxPerfRead={read}"] if read else []), *extra,
        ], cwd=exe.parent, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        rt.started = time.monotonic()
        others, shared = Neighbours(game.pid), set()

        def done():
            others.sample()
            if len(others.samples) % 5 == 0 and playing():  # both games share the graphics card, so the numbers would mean nothing
                shared.add(len(others.samples))
            if shared and not alongside:
                raise SystemExit("The player opened Calyx or another game during the measurement. Nothing was recorded. Measure again later.")
            return game.poll() is not None
        rt.until(done, 150 + steps * (seconds + 7), f"Timed out. See {out / 'perf.log'}")
    print("Peak", rt.peak_private_mib, "MiB, least commit free", rt.min_commit_mib)
    others.report()
    if shared:
        print("ANOTHER GAME WAS OPEN. Compare only with runs taken right before or after this one.")
    summary((out / "perf.log").read_text(encoding="utf-8", errors="replace"))
    print(out)


class Unseen:
    """A process on its own Windows desktop: a real window for the game, and nothing on the player's screen."""

    def __init__(self, command, cwd):
        class Startup(ctypes.Structure):
            _fields_ = [("cb", wintypes.DWORD), ("reserved", wintypes.LPWSTR), ("desktop", wintypes.LPWSTR), ("title", wintypes.LPWSTR),
                        *((n, wintypes.DWORD) for n in ("x", "y", "w", "h", "cw", "ch", "fill", "flags")),
                        ("show", wintypes.WORD), ("size2", wintypes.WORD), ("data2", ctypes.c_void_p),
                        ("i", wintypes.HANDLE), ("o", wintypes.HANDLE), ("e", wintypes.HANDLE)]
        user = ctypes.WinDLL("user32", use_last_error=True)
        kernel = ctypes.WinDLL("kernel32", use_last_error=True)
        user.CreateDesktopW.restype = wintypes.HANDLE
        user.CreateDesktopW.argtypes = [wintypes.LPCWSTR, ctypes.c_void_p, ctypes.c_void_p, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p]
        self.desktop = user.CreateDesktopW("CalyxCheck", None, None, 0, 0x10000000, None)
        if not self.desktop:
            raise ctypes.WinError(ctypes.get_last_error())
        start, made = Startup(desktop="CalyxCheck"), (wintypes.HANDLE * 4)()
        start.cb = ctypes.sizeof(start)
        line = ctypes.create_unicode_buffer(subprocess.list2cmdline(command))
        if not kernel.CreateProcessW(None, line, None, None, False, 0, None, str(cwd), ctypes.byref(start), made):
            raise ctypes.WinError(ctypes.get_last_error())
        self.pid = ctypes.cast(made, ctypes.POINTER(wintypes.DWORD))[4]
        self.process = psutil.Process(self.pid)
        self.user = user

    def poll(self):
        return None if self.process.is_running() else 0

    def terminate(self):
        self.process.terminate()

    def wait(self, timeout=None):
        self.process.wait(timeout)

    def close(self):
        """Close the window as a player would, so the game saves whatever it saves on the way out."""
        found, kind = [], ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
        self.user.EnumDesktopWindows.argtypes = [wintypes.HANDLE, kind, wintypes.LPARAM]

        def each(window, _):
            owner = wintypes.DWORD()
            self.user.GetWindowThreadProcessId(window, ctypes.byref(owner))
            if owner.value == self.pid and self.user.IsWindowVisible(window):
                found.append(window)
                self.user.PostMessageW(window, 0x10, 0, 0)
            return True
        self.user.EnumDesktopWindows(self.desktop, kind(each), 0)
        return len(found)


PLAYER = """[/Script/Engine.GameUserSettings]
Version=5
FullscreenMode=1
LastConfirmedFullscreenMode=1
ResolutionSizeX=2560
ResolutionSizeY=1440
LastUserConfirmedResolutionSizeX=2560
LastUserConfirmedResolutionSizeY=1440
bUseVSync=False
PreferredFullscreenMode=1
FrameRateLimit=0.000000

[ScalabilityGroups]
sg.ResolutionQuality=100
""" + "".join(f"sg.{g}Quality=3\n" for g in "ViewDistance AntiAliasing Shadow GlobalIllumination Reflection PostProcess Texture Effects Foliage Shading Landscape".split())


def start_settings(case):
    """Open the real game once and compare GameUserSettings.ini before and after."""
    user = STAGE / "StartUser"
    file = user / "Saved/Config/Windows/GameUserSettings.ini"

    def read():
        ini = configparser.ConfigParser(strict=False, interpolation=None)
        ini.optionxform = str
        ini.read(file, encoding="utf-8-sig")
        wanted = ("FullscreenMode", "LastConfirmedFullscreenMode", "ResolutionSizeX", "ResolutionSizeY", "FrameRateLimit", "bUseVSync", "Tuning")
        out = {k: v for part in ini.sections() for k, v in ini[part].items() if k in wanted or k.startswith("sg.")}
        groups = {v for k, v in out.items() if k.startswith("sg.") and k != "sg.ResolutionQuality"}
        kept = {k: v for k, v in out.items() if not k.startswith("sg.") or k == "sg.ResolutionQuality"}
        return {**kept, "groups": "/".join(sorted(groups))} if out else {}
    if case != "again":
        shutil.rmtree(user, ignore_errors=True)
        file.parent.mkdir(parents=True)
    if case == "player":
        file.write_text(PLAYER, encoding="utf-8")
    elif case == "again":  # the same player later goes back to Epic at full resolution without a limit
        text = re.sub(r"(sg\.(?!Resolution)\w+)=\d", r"\1=3", file.read_text(encoding="utf-8-sig"))
        text = re.sub(r"sg\.ResolutionQuality=.*", "sg.ResolutionQuality=100", text)
        file.write_text(re.sub(r"FrameRateLimit=.*", "FrameRateLimit=0.000000", text), encoding="utf-8")
    before = read()
    out = ROOT / "results" / time.strftime(f"start-{case}-%Y%m%d-%H%M%S")
    with LocalRuntime(out) as rt:
        rt.check_memory(3400)
        exe = stage()
        game = rt.children["start"] = Unseen([str(exe), "/Game/Calyx/Clearing", "-HuntPlayers=1", "-nosound", "-NoSplash", "-unattended",
                                              "-NoCrashDialog", "-NoSendAnalytics", "-multihome=127.0.0.1", f"-UserDir={user}"], exe.parent)
        rt.started = time.monotonic()
        opened = [0.0]

        def settled():
            if game.poll() is not None:
                raise SystemExit("The game closed by itself.")
            opened[0] = opened[0] or (time.monotonic() if "Tuning" in read() else 0.0)
            return opened[0] and time.monotonic() - opened[0] > 12
        rt.until(settled, 90, f"The starting settings were never written. {read()}")
        windows = game.close()
        rt.until(lambda: game.poll() is not None, 30, f"The game did not close ({windows} windows).")
    after = read()
    print(f"== {case}")
    for key in sorted({*before, *after}):
        print(f"  {key:30}{before.get(key, '-'):>14}  ->  {after.get(key, '-')}")


def summary(log):
    rows = [dict(re.findall(r"(\w+)=(\S+)", line)) for line in re.findall(r"CALYXPERF (view=.*)", log)]
    for line in re.findall(r"CALYXPERF ((?!view=|worst).*)", log):
        print(line)
    print(f"{'view':12}{'set':12}{'ms':>7}{'p99':>7}{'max':>7}{'gpu':>7}{'gpu99':>7}{'hitch':>6}{'fps':>5}{'game99':>8}{'rend99':>7}{'draws':>6}{'gpu vs first':>14}")
    first = {}
    for r in rows:
        base = first.setdefault(r["view"], float(r["gpu"]))
        gpu = float(r["gpu"])
        print(f"{r['view']:12}{r['set']:12}{r['frame']:>7}{r['p99']:>7}{r['max']:>7}{r['gpu']:>7}{r['gpu99']:>7}{r['hitches']:>6}"
              f"{1000 / max(float(r['frame']), .01):5.0f}{r['game99']:>8}{r['render99']:>7}{r['draws']:>6}{gpu - base:+8.2f}{100 * (gpu / base - 1):+5.0f}%")
    for line in re.findall(r"CALYXPERF (worst .*)", log):
        if float(re.search(r"frame=([\d.]+)", line)[1]) > 25:
            print(line)


if __name__ == "__main__":
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("--views", default="town;arena;west", help="places, moving after a colon: town;arena:move;west:turn")
    a.add_argument("--sets", default="base@")
    a.add_argument("--size", type=int, nargs=2, default=(2560, 1440))
    a.add_argument("--seconds", type=float, default=8, help="a moving view repeats every 4 s, so use a multiple of 4")
    a.add_argument("--read", default="", help="console variables to report under each set")
    a.add_argument("--shots", action="store_true", help="keep a picture of each still view")
    a.add_argument("--build", action="store_true")
    a.add_argument("--cook", action="store_true")
    a.add_argument("--kept", default="", help="measure a copy of cache/perfstage made earlier, such as perfstage-before, just as it is")
    a.add_argument("--no-run", action="store_true")
    a.add_argument("--start", choices=("player", "again", "fresh"), help="instead: open the game once and show what it does to saved graphics settings")
    a.add_argument("--quiet", action="store_true", help="start only once other programs are calm, for p99 and hitches")
    a.add_argument("--alongside", action="store_true", help="work even while the player has a game open, and say so in the output")
    a.add_argument("--wait", type=float, default=30, help="minutes to wait for the editor, the player or memory")
    a.add_argument("extra", nargs="*")
    o = a.parse_args()
    if o.build:
        patiently(build, o.wait, False, o.alongside)
    if o.cook:
        patiently(cook, o.wait, False, o.alongside)
    if o.start:
        patiently(lambda: start_settings(o.start), o.wait, True, o.alongside)
    elif not o.no_run:
        patiently(lambda: (o.quiet and quiet(), run(views(o.views), o.sets, o.size, o.seconds, o.shots, o.read, o.extra, o.kept, o.alongside)), o.wait, True, o.alongside)
