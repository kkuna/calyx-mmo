"""Run only the isolated, loopback-only editor build. No system policy changes."""
from pathlib import Path
import ipaddress
import json
import os
import re
import shutil
import socket
import subprocess
import sys
import time
import uuid

import psutil

from run_slots import CACHE, DRAWN, PLAIN, ROOT, Job, Turn, memory_mib, port_of, unfinished_build

SHADOW = CACHE / "local/Engine/Binaries/Win64"
BASE = Path(os.environ.get("CALYX_UE", "C:/Program Files/Epic Games/UE_5.9")) / "Engine/Binaries/Win64"
PROJECT = ROOT / "Calyx/Calyx.uproject"
# Editor scripts that only look. Any other may save into the project, so it runs alone.
READ_ONLY = {"verify_content", "probe_anims", "probe_bones"}
QUIET = [
    "-BaseFromWorkingDir", "-NoSplash", "-NoLiveCoding", "-notraceserver", "-traceautostart=0",
    "-NoZenAutoLaunch", "-NoMessaging", "-NoP4", "-NoSourceControl", "-unattended", "-NoCrashDialog",
    "-NoSendAnalytics", "-multihome=127.0.0.1", "-NoAutoRecompile",
    "-DDC=(ProjectPak,EnginePak=InstalledEnginePak,Local)",
    "-ini:EditorSettings:[/Script/UnrealEd.AnalyticsPrivacySettings]:bSendUsageData=False,[/Script/UnrealEd.CrashReportsPrivacySettings]:bSendUnattendedBugReports=False",
]


# Smaller transient targets for local capture on the same PC as workers and the server.
# Never applied to a visible window, staged executable, commandlet or unattended pilot by default.
COMPACT_PREVIEW = {
    "r.Nanite.Streaming.StreamingPoolSize": 96,
    "r.TSR.History.ScreenPercentage": 100,
    "r.LumenScene.SurfaceCache.AtlasSize": 2048,
    "r.Lumen.ScreenProbeGather.RadianceCache.ProbeResolution": 16,
    "r.LumenScene.SurfaceCache.CardTexelDensityScale": 70,
    "r.Shadow.Virtual.MaxPhysicalPages": 1024,
    "r.Shadow.Virtual.ResolutionLodBiasDirectional": 0,
    "r.ScreenPercentage": 76,
    "r.VolumetricFog.GridPixelSize": 16,
    "r.VolumetricFog.GridSizeZ": 64,
    "r.Lumen.Reflections.Allow": 0,
    "r.Lumen.TraceMeshSDFs": 0,
    "r.AntiAliasingMethod": 2,
    "r.Lumen.ScreenProbeGather.DownsampleFactor": 24,
    "r.GlobalDistanceField.ClipmapCount": 4,
    "r.LumenScene.GlobalSDF.Resolution": 160,
}

# Opt-in (-CalyxTwoWindows) server trim for the local headless Development Editor server:
# skips shader compilation, UBT AutoSDK probing, embedded Python, AssetRegistry dependency
# gathering/cache writes, and DistanceField/Lumen/VSM metadata that a -nullrhi server never renders.
TWO_WINDOWS_SERVER_INI = (
    "[/Script/Engine.RendererSettings]:r.GenerateMeshDistanceFields=False",
    "[/Script/Engine.RendererSettings]:r.DynamicGlobalIlluminationMethod=0",
    "[/Script/Engine.RendererSettings]:r.ReflectionMethod=0",
    "[/Script/Engine.RendererSettings]:r.Shadow.Virtual.Enable=0",
    "[ConsoleVariables]:Engine.Python.IsEnabledByDefault=0",
    "[ConsoleVariables]:AssetRegistry.DisableDirectoryWatcher=1",
    "[ConsoleVariables]:r.MeshCardRepresentation.SkeletalMesh=0",
    "[ConsoleVariables]:r.Streaming.PoolSize=1",
    "[ConsoleVariables]:r.Nanite.Streaming.StreamingPoolSize=1",
    "[ConsoleVariables]:r.PSOPrecaching=0",
    "[DevOptions.Shaders]:NumUnusedShaderCompilingThreads=0",
    "[DevOptions.Shaders]:NumUnusedShaderCompilingThreadsDuringGame=0",
)

# Opt-in (-CalyxTwoWindows) pre-RHI limits for modular Development Editor -game clients
# (Shipping clients ignore -ini: and apply the matching set before RHIInit in CalyxTwoWindows.cpp).
TWO_WINDOWS_EDITOR_CLIENT = {
    "r.PSOPrecaching": 0,
    "r.PSOPrecache.GlobalShaders": 0,
    "r.PSOPrecache.Components": 0,
    "r.PSOPrecache.KeepInMemoryForActiveMaterials": 0,
    "r.Nanite.Streaming.StreamingPoolSize": 64,
    "r.Nanite.Streaming.NumInitialRootPages": 256,
    "r.Nanite.Streaming.MaxPendingPages": 32,
    "r.Nanite.Streaming.MaxPageInstallsPerFrame": 32,
    "r.Streaming.PoolSize": 256,
    "r.Streaming.LimitPoolSizeToVRAM": 1,
    "r.Streaming.MaxTempMemoryAllowed": 16,
    "r.RenderTargetPoolMin": 128,
    "r.Lumen.DiffuseIndirect.Allow": 0,
    "r.Lumen.Reflections.Allow": 0,
    "r.DistanceFieldAO": 0,
    "r.DistanceFieldShadowing": 0,
    "r.AOGlobalDistanceField": 0,
    "r.MeshCardRepresentation.SkeletalMesh": 0,
    "r.Shadow.Virtual.Enable": 0,
    "r.Shadow.Virtual.MaxPhysicalPages": 256,
    "r.VolumetricFog": 0,
    "r.VolumetricCloud": 0,
    "r.VRS.EnableSoftware": 0,
    "r.AntiAliasingMethod": 1,
    "r.ScreenPercentage": 75,
    "d3d12.UploadHeap.PoolAllocationStrategy": 0,
    "d3d12.UploadHeap.BigBlock.PoolSize": 8 * 1024 * 1024,
    "d3d12.DefaultBuffer.PoolAllocationStrategy": 0,
    "d3d12.PoolAllocator.ReadOnlyTextureVRAMPoolSize": 16 * 1024 * 1024,
    "d3d12.VRAMBufferPoolDefrag": 0,
    "d3d12.VRAMTexturePoolDefrag": 0,
    "D3D12.ZeroBufferSizeInMB": 1,
    "D3D12.GlobalResourceDescriptorHeapSize": 262144,
    "D3D12.LocalViewHeapSize": 131072,
    "D3D12.OnlineDescriptorHeapSize": 131072,
    "D3D12.BindlessOnlineDescriptorHeapSize": 131072,
}


def preview_override(args, *, render, staged, visible):
    if (staged or visible or not render or "-RenderOffscreen" not in args or "-game" not in args
            or os.environ.get("CALYX_PREVIEW_MEMORY", "").lower() != "compact"):
        return []
    return ["-ini:Engine:" + ",".join(f"[SystemSettings]:{k}={v}" for k, v in COMPACT_PREVIEW.items())]


def two_windows_server_override(args, *, render, staged):
    if staged or render or "-server" not in args or "-nullrhi" not in args or "-CalyxTwoWindows" not in args:
        return [], {}
    extra_args = [
        "-NoShaderCompile",
        "-NoDependsGathering",
        "-NoAssetRegistryCacheWrite",
        "-ini:Engine:" + ",".join(TWO_WINDOWS_SERVER_INI),
    ]
    return extra_args, {"UE_SKIP_UBT_SDK_SETUP": "1"}


def two_windows_editor_client_override(args, *, render, staged):
    if staged or not render or "-game" not in args or "-CalyxTwoWindows" not in args:
        return []
    return ["-ini:Engine:" + ",".join(f"[SystemSettings]:{k}={v}" for k, v in TWO_WINDOWS_EDITOR_CLIENT.items())]


def commit_headroom_mib():
    return memory_mib()[0]


def writes_project(args):
    """Arguments that make Unreal save into the project, where a run beside it would read half a file."""
    text = " ".join(args).lower()
    script = re.search(r"-script=.*?(\w+)\.py\b", text)
    return "-run=cook" in text or "-calyxnavbake" in text or "-run=pythonscript" in text and not (script and script[1] in READ_ONLY)


class GaveWay(RuntimeError):
    """This run made room for the one beside it. That says nothing about the game."""


def run_again():
    """Do the whole command over, alone this time, so it cannot have to give way twice. Ends this process with its result."""
    if not Path(sys.argv[0]).is_file():  # typed in or piped in, so there is nothing to start again
        return
    print("This check stopped to leave memory for the one beside it. It starts again from the beginning, alone.", flush=True)
    job = Job()
    child = subprocess.Popen([sys.executable, *sys.orig_argv[1:]], env=dict(os.environ, CALYX_QUIET="1"))
    job.add(child)
    raise SystemExit(child.wait())


class LocalRuntime:
    """One run of Unreal: a server, its clients and their end. It waits for its turn first, see run_slots.py.

    Say what the run is, and it gets the right kind of turn:
      quiet=True    it measures time or frame rate, or takes most of the PC, so nothing of ours may run beside it
      writes=True   it saves into the project: a cook, an import, a bake
      drawn, plain  how many of its processes draw and how many do not, the server included. Memory is set aside for them.
    Use rt.port for the server, never a fixed number.
    """

    def __init__(self, out, *, quiet=False, writes=False, drawn=1, plain=2):
        self.out = Path(out)
        self.writes = writes
        self.children = {}
        self.observed = set()
        self.next_check = 0
        self.checks = 0
        self.min_commit_mib = None
        self.peak_private_mib = {}
        self.next_memory_check = 0
        self.interactive = self.out.parent == CACHE / "play"
        # Scripted runs make way for the player and for the PC's memory. An import or a packaging cook is left to finish.
        self.scripted = self.out.parent == ROOT / "results" or not (self.interactive or writes)
        need = (0, 0) if self.interactive else tuple(drawn * d + plain * p for d, p in zip(DRAWN, PLAIN))
        self.turn = Turn(" ".join([Path(sys.argv[0]).name, *sys.argv[1:]])[:90], alone=quiet or writes or bool(os.environ.get("CALYX_QUIET")),
                         owner=self.interactive, need=need, out=self.out)
        self.port = self.job = None
        self.saved = ROOT / "Calyx/Saved"
        self.play_signal = self.turn.signal
        self.last_signal = None
        self.stop_file = None

    def __enter__(self):
        self.turn.take()
        try:
            self.port = port_of(self.turn.slot)
            self.out.mkdir(exist_ok=True, parents=True)
            (CACHE / "ddc").mkdir(exist_ok=True, parents=True)
            self.last_signal = self.play_signal.stat().st_mtime_ns if self.play_signal.exists() else None
            if stopped := unfinished_build():
                text = f"A build was stopped part way ({stopped}). Run scripts/build.ps1 again."
                if not self.interactive:
                    raise SystemExit(text)
                print(text, "Calyx may not start until then.", flush=True)
            trace = "UnrealEditor-TraceLog.dll"
            if not SHADOW.resolve().is_relative_to(CACHE.resolve()) or (SHADOW / trace).read_bytes() != (CACHE / "trace-build" / trace).read_bytes():
                raise RuntimeError("Prepare the local runtime with local_editor.py first.")
            if (SHADOW / trace).read_bytes() == (BASE / trace).read_bytes():
                raise RuntimeError("The local runtime must have tracing TCP control excluded.")
            if not self.interactive:
                self.job = Job()
                if not self.writes:
                    self._own_folder()
        except BaseException:
            self.turn.release()
            raise
        return self

    def _own_folder(self):
        """Unreal writes its settings, logs, screenshots, crash reports and asset lists as it runs. Each slot has a folder for them.
        It starts from the settings of the local game every time, so a check sees the same ones whichever slot it gets."""
        self.saved = CACHE / "slots" / str(self.turn.slot) / "Saved"
        settings = self.saved / "Config/WindowsEditor"
        shutil.rmtree(settings, ignore_errors=True)
        settings.mkdir(parents=True, exist_ok=True)
        for file in (ROOT / "Calyx/Saved/Config/WindowsEditor").glob("*.ini"):
            shutil.copy2(file, settings)

    def check_memory(self, reserve_mib=1152):
        # Never interrupt an interactive game for a measurement. Give the OS room
        # to commit memory for apps outside these background test processes.
        if not self.scripted:
            return
        ram = 2560
        if self.turn.younger:  # Of two runs, the one that came second gives way first. Then the other has room again.
            reserve_mib, ram = reserve_mib + 1536, ram + 768
        available = commit_headroom_mib()
        self.min_commit_mib = min(self.min_commit_mib, available) if self.min_commit_mib is not None else available
        now = time.monotonic()
        if now >= self.next_memory_check:
            self.next_memory_check = now + .5
            for name, child in self.children.items():
                if child.poll() is None:
                    try:
                        private = psutil.Process(child.pid).memory_info().private
                        self.peak_private_mib[name] = max(self.peak_private_mib.get(name, 0), round(private / 1024**2))
                    except psutil.NoSuchProcess:
                        pass
        free_ram = memory_mib()[1]
        if available < reserve_mib or free_ram < ram:
            kind = GaveWay if self.turn.younger else RuntimeError
            raise kind(f"Playtest stopped to preserve system memory ({available} MiB of commit and {free_ram} MiB of RAM free). "
                       "Use fewer Unreal processes or reduce rendered views and captures.")

    def start(self, name, args, *, render=False, visible=False, sound=False, staged=False):
        self.check_memory(3400 if render else 2050)
        if name in self.children:
            raise ValueError(f"Repeated child name {name}")
        for port in re.findall(r"(?:-port=|-HuntPort=|127\.0\.0\.1:)(\d+)", " ".join(args)):
            if int(port) != self.port:
                raise ValueError(f"This run has port {self.port}, not {port}. Use rt.port, or it meets the run in the other slot.")
        if writes_project(args) and not self.turn.alone:
            raise ValueError("This saves into the project. Start it with LocalRuntime(out, writes=True).")
        extra_env = {}
        if staged:
            from check_package import CLIENT
            # Use the shipping executable directly so the process we supervise owns the socket.
            if not CLIENT.is_file() or not render or "-CalyxLocalGuests" not in args:
                raise RuntimeError("A staged local player requires the packaged Windows client.")
            cwd = CLIENT.parent
            cmd = [str(CLIENT), *args, f"-CalyxPort={self.port}",
                   "-multihome=127.0.0.1", "-NoSplash", "-NoSendAnalytics", "-NoCrashDialog"]
            if not visible:
                cmd.append("-unattended")
        else:
            exe = SHADOW / ("UnrealEditor.exe" if render else "UnrealEditor-Cmd.exe")
            cwd = BASE
            cmd = [str(exe), str(PROJECT), *args, *QUIET, "-abslog=" + str(self.out / (name + ".log")), f"-CalyxPort={self.port}"]
            if self.saved.parent != ROOT / "Calyx":
                cmd.append("-UserDir=" + str(self.saved.parent))
            if name == "server" and "-server" in args:
                run_id = uuid.uuid4().hex.upper()
                self.stop_file = self.saved / "LocalPlay" / f"{run_id}.stop"
                cmd.append(f"-CalyxLocalStop={run_id}")
            server_args, extra_env = two_windows_server_override(args, render=render, staged=staged)
            if server_args:
                cmd.extend(server_args)
                print(name, "uses lean two-window server settings", flush=True)
        two_win_editor = two_windows_editor_client_override(args, render=render, staged=staged)
        if two_win_editor:
            cmd.extend(two_win_editor)
            print(name, "uses two-window low-memory graphics", flush=True)
        else:
            override = preview_override(args, render=render, staged=staged, visible=visible)
            if override:
                cmd.extend(override)
                print(name, "uses compact offscreen graphics", flush=True)
        if not sound:
            cmd.append("-nosound")
        si = subprocess.STARTUPINFO()
        si.dwFlags |= subprocess.STARTF_USESHOWWINDOW
        si.wShowWindow = 1 if visible else subprocess.SW_HIDE
        env = dict(os.environ, **{"UE-LocalDataCachePath": str(CACHE / "ddc")}, **extra_env)
        child = subprocess.Popen(cmd, env=env, cwd=cwd, startupinfo=si, stdin=subprocess.DEVNULL,
                                 stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                                 creationflags=0 if visible else subprocess.CREATE_NO_WINDOW | subprocess.BELOW_NORMAL_PRIORITY_CLASS)
        self.children[name] = child
        if self.job:
            self.job.add(child)
        self.next_check = 0
        self.started = time.monotonic()
        print(name, child.pid, flush=True)
        return child

    def check(self):
        now = time.monotonic()
        if now < self.next_check:
            return
        if self.scripted and self.play_signal.exists() and self.play_signal.stat().st_mtime_ns != self.last_signal:
            raise InterruptedError("Scripted hunt stopped to let the player open Calyx.")
        self.check_memory()
        self.checks += 1
        self.next_check = now + (0.045 if now - self.started < 5 else 0.55)
        for role, p in self.children.items():
            if p.poll() is not None:
                continue
            try:
                for s in psutil.Process(p.pid).net_connections(kind="inet"):
                    if not s.laddr or (s.type == socket.SOCK_STREAM and s.status != psutil.CONN_LISTEN):
                        continue
                    ip, port = s.laddr
                    rec = (role, "udp" if s.type == socket.SOCK_DGRAM else "tcp", ip, port)
                    self.observed.add(rec)
                    if not ipaddress.ip_address(ip).is_loopback:
                        raise RuntimeError("Stopped trial due to a non-local endpoint: " + str(rec))
            except psutil.NoSuchProcess:
                continue

    def until(self, predicate, limit, message):
        deadline = time.monotonic() + limit
        while True:
            self.check()
            if predicate():
                return
            if time.monotonic() > deadline:
                raise TimeoutError(message)
            time.sleep(.05 if time.monotonic() - self.started < 5 else .2)

    def _stop_server(self):
        server = self.children.get("server")
        if self.stop_file is None or not server or server.poll() is not None:
            return
        # Process termination bypasses UWorld::EndPlay and may leave queued writes behind.
        # Let the server flush each player, even when the last window closes via Alt+F4.
        self.stop_file.parent.mkdir(parents=True, exist_ok=True)
        self.stop_file.touch(exist_ok=False)
        try:
            self.until(lambda: server.poll() is not None, 18,
                       "Calyx server did not finish saving within 18 seconds. Check server.log.")
            if server.returncode:
                raise RuntimeError(f"Local server stopped with {server.returncode} during shutdown. Check server.log.")
        finally:
            self.stop_file.unlink(missing_ok=True)

    def __exit__(self, exc_type, exc, traceback):
        try:
            # An endpoint or memory violation requires immediate teardown. Otherwise let all
            # completed sessions, including a user closing both windows, finish saving.
            if exc_type is None or exc_type is KeyboardInterrupt or isinstance(exc, ChildProcessError):
                self._stop_server()
        finally:
            try:
                for child in reversed(list(self.children.values())):
                    if child.poll() is None:
                        child.terminate()
                for child in self.children.values():
                    child.wait(timeout=20)
                if self.scripted:
                    (self.out / "memory.json").write_text(json.dumps({
                        "minCommitHeadroomMiB": self.min_commit_mib, "peakPrivateMiB": self.peak_private_mib,
                        "slot": self.turn.slot, "besideAnother": self.turn.younger}, indent=2))
                (self.out / "endpoints.json").write_text(json.dumps({"samples":self.checks, "bound":sorted(self.observed)}, indent=2))
            finally:
                if self.job:
                    self.job.close()
                self.turn.release()
        if isinstance(exc, GaveWay):
            run_again()


def editor_script(file):
    script = Path(__file__).resolve().parent / file
    if script.resolve().parent != Path(__file__).resolve().parent or not script.is_file() or script.suffix != ".py":
        raise ValueError("Expected a script under scripts/")
    out = CACHE / "imports" / (script.stem + "-" + time.strftime("%Y%m%d-%H%M%S"))
    print("Report:", out, flush=True)
    render = script.stem.endswith("_import") or script.stem == "bake"
    with LocalRuntime(out, writes=script.stem not in READ_ONLY, drawn=int(render), plain=1) as rt:
        mode = ["-AllowCommandletRendering", "-RenderOffscreen"] if render else ["-nullrhi"]
        if script.stem == "workshop_props":
            # Match the explicit factories used by this pack's scale and material checks.
            mode.append("-ini:Engine:[ConsoleVariables]:Interchange.FeatureFlags.Import.FBX=False,"
                        "[ConsoleVariables]:Interchange.FeatureFlags.Import.Texture=False")
        p = rt.start("editor", ["-run=pythonscript", "-script=" + str(script), *mode])
        rt.until(lambda: p.poll() is not None, 1200, f"Timed out, see {out}")
    log = out / "editor.log"
    lines = log.read_text(encoding="utf-8", errors="replace").splitlines() if log.exists() else []
    print("\n".join([s for s in lines if "LogPython:" in s or "Error:" in s][-20:]))
    if p.returncode != 0 or not any("Python script executed successfully" in s for s in lines):
        raise SystemExit(f"{file} failed with exit code {p.returncode}. See {log}")


if __name__ == "__main__":
    for f in sys.argv[1:]:
        editor_script(f)
