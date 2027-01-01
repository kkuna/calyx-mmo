"""Stage a private editor runtime with UE's optional TCP trace control compiled out.

Run after generating project build files via build.ps1. All outputs are under cache.
This uses the local engine's TraceLog sources and the matching UBT toolchain.
Nothing in the installed engine or the machine's network settings is modified.
"""
from pathlib import Path
import argparse
import os
import re
import shutil
import subprocess

from run_slots import Turn

HOME = Path(__file__).resolve().parents[1]
BUILD = HOME / "Calyx/Intermediate/Build/Win64/x64"
CACHE = HOME / "cache"
OUT = CACHE / "trace-build"
STAGE = CACHE / "local/Engine"
ENGINE = Path(os.environ.get("CALYX_UE", "C:/Program Files/Epic Games/UE_5.9")) / "Engine"


def compile_module():
    src = ENGINE / "Source"
    rsp = BUILD / "UnrealEditor/Development/Calyx/Calyx.Shared.rsp"
    defs = BUILD / "CalyxEditor/Development/Core/SharedDefinitions.Core.Cpp20.h"
    if not rsp.exists() or not defs.exists():
        raise SystemExit("Run scripts/build.ps1 for this project first.")
    includes = [Path(p) for p in re.findall(r'^/external:I "([^"]+)"', rsp.read_text(encoding="utf-8-sig"), re.M) if Path(p).is_absolute()]
    msvc = next(p.parent for p in includes if p.name.lower() == "include" and "msvc" in str(p).lower())
    kit = next(p.parents[2] / "lib" / p.parent.name for p in includes if p.name == "ucrt")
    bins = msvc / "bin/Hostx64/x64"
    header = OUT / "TraceBuild.h"
    header.write_text(f'#include "{defs.as_posix()}"\n' + """
#undef TRACELOG_API
#undef TRACELOG_NON_ATTRIBUTED_API
#define TRACELOG_API DLLEXPORT
#define TRACELOG_NON_ATTRIBUTED_API DLLEXPORT
#define SUPPRESS_PER_MODULE_INLINE_FILE
#define UE_TRACE_SUPPRESS_ASSERT
#define UE_TRACE_ALLOW_TCP_CONTROL 0
#define UE_TRACE_ALLOW_TCP_TRACING 0
#define UE_MODULE_NAME "TraceLog"
#define UE_PLUGIN_NAME ""
#define UE_DEPRECATED_FORGAME UE_DEPRECATED
#define UE_DEPRECATED_FORENGINE UE_DEPRECATED
""", encoding="utf-8")
    flags = [
        "/nologo", "/c", "/external:W0", "/O2", "/MD", "/GR-", "/EHsc", "/GS", "/utf-8", "/Zp8",
        "/Zc:preprocessor", "/Zc:__cplusplus", "/permissive-", "/Zc:strictStrings-", "/std:c++20",
        "/D_WINDLL", "/D_DISABLE_EXTENDED_ALIGNED_STORAGE", "/D_CRT_SECURE_NO_WARNINGS",
        "/DPLATFORM_EXCEPTIONS_DISABLED=0", "/DSAL_NO_ATTRIBUTE_DECLARATIONS=1", "/FI" + str(header),
    ]
    includes += [src, src/"Runtime/Core/Public", src/"Runtime/TraceLog/Public", src/"Runtime/TraceLog/Private",
                 src/"Runtime/AutoRTFM/Public", src/"ThirdParty/GuidelinesSupportLibrary/GSL-1144/include",
                 src/"ThirdParty/AtomicQueue"]
    files = [p for p in sorted((src/"Runtime/TraceLog/Private").rglob("*.cpp"))
             if "Detail" not in p.parts or p.parent.name == "Windows"]
    command = [bins / "cl.exe", *flags, *[("/external:I" if p.is_relative_to(msvc) or "Windows Kits" in str(p) else "/I") + str(p) for p in includes], *files]
    subprocess.run(command, cwd=OUT, check=True)
    binary = OUT / "UnrealEditor-TraceLog.dll"
    libs = [msvc/"lib/x64", kit/"um/x64", kit/"ucrt/x64"]
    subprocess.run([bins / "link.exe", "/NOLOGO", "/DLL", "/MACHINE:X64", "/DYNAMICBASE", "/NXCOMPAT",
                    "/OPT:REF", "/OUT:" + str(binary), *["/LIBPATH:" + str(p) for p in libs],
                    *[p.stem+".obj" for p in files], "kernel32.lib", "advapi32.lib", "ws2_32.lib", "user32.lib"],
                   cwd=OUT, check=True)
    def exports(path):
        symbols = subprocess.check_output([bins / "dumpbin.exe", "/nologo", "/exports", path], text=True)
        return set(re.findall(r"^\s+\d+\s+[\dA-F]+\s+[\dA-F]+\s+(\S+)", symbols, re.M))
    local = exports(binary)
    if not local or local != exports(ENGINE / "Binaries/Win64" / binary.name):
        raise SystemExit("The TraceLog interface does not match this editor.")
    print(f"TCP trace listener excluded at build time. Verified {len(local)} exports.", flush=True)
    return binary


def stage_editor(binary):
    """Keep normal Unreal resources under their installed BaseDir, with private runtime binaries."""
    source = ENGINE / "Binaries/Win64"
    target = STAGE / "Binaries/Win64"
    target.mkdir(exist_ok=True, parents=True)
    if not target.resolve().is_relative_to(CACHE.resolve()) or target.resolve() == source.resolve():
        raise SystemExit("Expected a trial-local editor staging directory.")
    for f in source.iterdir():
        if not f.is_file() or f.name == binary.name:
            continue
        if f.name not in ("UnrealEditor.exe", "UnrealEditor-Cmd.exe", "UnrealEditor.modules") and not (
            f.suffix.lower() == ".dll" and (f.name.startswith("UnrealEditor-") or not f.name.startswith("Unreal"))
        ):
            continue
        dest = target / f.name
        if not dest.exists() or dest.stat().st_mtime_ns != f.stat().st_mtime_ns or dest.stat().st_size != f.stat().st_size:
            shutil.copy2(f, dest)
    # Windows resolves the DirectX 12 Agility SDK relative to the running EXE.
    shutil.copytree(source / "D3D12", target / "D3D12", dirs_exist_ok=True)
    shutil.copy2(binary, target / binary.name)
    print("Local editor runtime ready:", target)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compile-only", action="store_true")
    args = parser.parse_args()
    with Turn("local_editor.py", alone=True):  # every run uses these files
        OUT.mkdir(exist_ok=True, parents=True)
        binary = compile_module()
        if not args.compile_only:
            stage_editor(binary)


if __name__ == "__main__":
    main()
