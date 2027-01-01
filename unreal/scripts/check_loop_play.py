"""Repeatable editor-only offscreen end-to-end desktop play-loop check (Part 7).

Launches ONE private NM_Standalone Unreal 5.9 offscreen desktop client (1600x900) through
scripts/local_runtime.py (enforcing commit/RAM headroom and loopback-only endpoint audits)
with isolated profile SQLite (-CalyxProfileTest=<id>) and isolated desktop preferences
(-CalyxDesktopTest=<id>). Never touches OS display/audio settings, real user saves, or real
Preferences.ini.

Supports both:
  - Short one-loop verification (default: --seconds 0)
  - 15-minute desktop play-loop soak target (--seconds 900)

Exercises per loop:
  1. Real Profile Chooser & Create Seeker / Enter (Loop 1) or Rejoin (Loop 2+)
  2. Walking (W+X) and Sprinting (W+LeftShift) via real PostProcessInput key injection
  3. Two weapon Q swaps (Spear -> Bow -> Spear) + real Bow draw/release damage on Training Automaton
  4. Character (C) & Inventory (I) panels + live bag preview/revert + Open & Closed HUD warm FPS
  5. Standalone F11 & Alt+Enter simulated display toggle + 15s confirm modal (Rollback & Keep)
  6. Escape menu & interactive settings via key injection + all 4 simulated quality levels + rollback
  7. Chat (Enter) typing while blocking movement/combat keys + delivery verification
  8. Synthetic focus loss while sprinting (Desktop->ActivationChanged), Click-to-Resume, post-resume move
  9. Sign out -> Choose -> Rejoin (Choose -> Ready -> Playing), repeating safely until --seconds

Synthetic / offscreen scope (labeled honestly in output & summary.json):
  - Single-process NM_Standalone offscreen editor client (-game -RenderOffscreen), -nosound.
  - Display modes and all 4 graphics quality tiers run over FCalScreen::Simulated() == true.
  - Focus loss uses synthetic ActivationChanged(false/true); audio suspend checked at CalyxPrefs::Suspended.
  - Sign-out calls Profile->ServerSignOut() (same RPC as the Sheet Sign Out button).
"""
import argparse
import hashlib
import ipaddress
import json
import os
from pathlib import Path
import re
import shutil
import sqlite3
import struct
import sys
import time

try:
    from local_runtime import ROOT, LocalRuntime
except ImportError:
    sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
    from local_runtime import ROOT, LocalRuntime

EXPECTED_WIDTH = 1600
EXPECTED_HEIGHT = 900
MIN_PNG_BYTES = 25_000
PNG_SIGNATURE = b"\x89PNG\r\n\x1a\n"
PNG_IEND_TRAILER = b"IEND\xaeB`\x82"
TARGET_SEEKER_NAME = "Vesper Reed"
TARGET_SLOT = 2

EXPECTED_SHOTS = (
    "01_choose.png",
    "02_create.png",
    "03_character_sheet.png",
    "04_gameplay_hud.png",
    "05_display_confirm.png",
    "06_escape_menu_display.png",
    "07_click_to_resume.png",
)

REQUIRED_MILESTONES = (
    "LOOPPLAY MILESTONE startup_ready",
    "LOOPPLAY MILESTONE profile_created_entered",
    "LOOPPLAY MILESTONE walk_ok",
    "LOOPPLAY MILESTONE sprint_ok",
    "LOOPPLAY MILESTONE weapon_swap1_ok",
    "LOOPPLAY MILESTONE dummy_damaged_ok",
    "LOOPPLAY MILESTONE weapon_swap2_ok",
    "LOOPPLAY MILESTONE ci_panels_ok",
    "LOOPPLAY MILESTONE hud_open_closed_ok",
    "LOOPPLAY MILESTONE f11_rollback_ok",
    "LOOPPLAY MILESTONE alt_enter_keep_ok",
    "LOOPPLAY MILESTONE display_fullscreen_roundtrip_ok",
    "LOOPPLAY MILESTONE settings_gameplay_ok",
    "LOOPPLAY MILESTONE settings_audio_ok",
    "LOOPPLAY MILESTONE quality_rollback_ok",
    "LOOPPLAY MILESTONE quality_all4_ok",
    "LOOPPLAY MILESTONE menu_settings_ok",
    "LOOPPLAY MILESTONE chat_ok",
    "LOOPPLAY MILESTONE focus_loss_resume_ok",
    "LOOPPLAY MILESTONE signout_ok",
    "LOOPPLAY MILESTONE rejoin_ok",
    "LOOPPLAY PASS ",
)

SHOT_MILESTONES = (
    "LOOPPLAY MILESTONE choose_captured",
    "LOOPPLAY MILESTONE create_captured",
    "LOOPPLAY MILESTONE character_sheet_captured",
    "LOOPPLAY MILESTONE gameplay_hud_captured",
    "LOOPPLAY MILESTONE display_confirm_captured",
    "LOOPPLAY MILESTONE escape_display_captured",
    "LOOPPLAY MILESTONE click_to_resume_captured",
)

REQUIRED_PREFS_LINES = (
    "[Calyx.Preferences]",
    "Sensitivity=1.0000",
    "Log=true",
    "Master=1.0000",
    "[Calyx.Bindings]",
    "Swap=Q",
)

BAD_LOG_TOKENS = (
    "LOOPPLAY FAIL",
    "LogCalyx: Error:",
    "Ensure condition failed",
    "Fatal error:",
)

SYNTHETIC_LABEL = {
    "mode": "synthetic_offscreen_editor_standalone",
    "process": "NM_Standalone UnrealEditor.exe -game -RenderOffscreen -nosound",
    "displayAndQuality": "Simulated via FCalScreen::Simulated()==true behind real FCalyxDesktop UI & 15s confirm modal (zero OS display/GPU changes)",
    "focusAndAudio": "Synthetic Desktop->ActivationChanged(false/true) with -nosound (audio suspend verified at CalyxPrefs::Suspended boundary)",
    "signOut": "Calls Profile->ServerSignOut() (same RPC as Character Sheet two-step Sign Out button)",
    "doesNotProve": [
        "Packaged Win64 shipping executable or remote multiplayer dedicated server",
        "Real Windows display mode switching or GPU scalability shader/render-state changes",
        "Live WASAPI audio output suspend/resume or OS Alt+Tab window activation",
        "Unconstrained hardware GPU 60+ FPS headroom when --max-fps is capped",
    ],
}

STATS_RE = re.compile(
    r"LOOPPLAY STATS startupSec=(?P<startupSec>[0-9.]+) "
    r"bucket=(?P<bucket>[A-Za-z0-9_]+) samples=(?P<samples>\d+)"
    r"(?: avgMs=(?P<avgMs>[0-9.]+) avgFps=(?P<avgFps>[0-9.]+) "
    r"p50Ms=(?P<p50Ms>[0-9.]+) p95Ms=(?P<p95Ms>[0-9.]+) "
    r"p99Ms=(?P<p99Ms>[0-9.]+) onePctLowFps=(?P<onePctLowFps>[0-9.]+) "
    r"maxMs=(?P<maxMs>[0-9.]+))?"
)

PASS_RE = re.compile(
    r"LOOPPLAY PASS synthetic_offscreen=1 loops=(?P<loops>\d+) "
    r"elapsedSec=(?P<elapsedSec>[0-9.]+) targetSec=(?P<targetSec>[0-9.]+) "
    r"dummyHits=(?P<dummyHits>\d+) qualityChanges=(?P<qualityChanges>\d+) "
    r"shots=(?P<shots>\d+) profileId=(?P<profileId>[A-Za-z0-9]+) desktopId=(?P<desktopId>[A-Za-z0-9]+)"
)


def validate_alnum_id(value, flag_name):
    if not re.fullmatch(r"[A-Za-z0-9]{4,40}", value):
        raise ValueError(f"{flag_name} must be 4..40 ASCII alphanumeric characters, got {value!r}")
    return value


def real_protected_paths(root=ROOT):
    paths = []
    local_app = os.environ.get("LOCALAPPDATA")
    if local_app:
        base = Path(local_app) / "Calyx"
        paths.extend([
            base / "Preferences.ini",
            base / "Local" / "Reach.sqlite",
            base / "Local" / "Reach.sqlite-wal",
            base / "Local" / "Reach.sqlite-shm",
        ])
    saved_cfg = Path(root) / "Calyx" / "Saved" / "Config"
    paths.extend([
        saved_cfg / "WindowsEditor" / "GameUserSettings.ini",
        saved_cfg / "Windows" / "GameUserSettings.ini",
    ])
    return paths


def snapshot_fingerprints(paths):
    snap = {}
    for p in paths:
        if p.exists():
            st = p.stat()
            snap[str(p)] = (st.st_size, st.st_mtime_ns)
        else:
            snap[str(p)] = None
    return snap


def find_tampered_paths(before, after):
    changed = []
    for key in sorted(set(before) | set(after)):
        if before.get(key) != after.get(key):
            changed.append(key)
    return changed


def validate_png(path, run_started):
    if not path.is_file():
        return None, f"{path.name}: missing"
    stat = path.stat()
    if stat.st_mtime < run_started - 1.0:
        return None, f"{path.name}: stale timestamp"
    if stat.st_size < MIN_PNG_BYTES:
        return None, f"{path.name}: suspiciously small ({stat.st_size} bytes)"
    data = path.read_bytes()
    if not data.startswith(PNG_SIGNATURE) or len(data) < 33:
        return None, f"{path.name}: invalid PNG signature"
    if data[12:16] != b"IHDR":
        return None, f"{path.name}: missing IHDR chunk"
    width, height = struct.unpack(">II", data[16:24])
    if width != EXPECTED_WIDTH or height != EXPECTED_HEIGHT:
        return None, f"{path.name}: expected {EXPECTED_WIDTH}x{EXPECTED_HEIGHT}, got {width}x{height}"
    if not data.endswith(PNG_IEND_TRAILER):
        return None, f"{path.name}: truncated PNG (missing IEND)"
    digest = hashlib.sha256(data).hexdigest()
    return (width, height, stat.st_size, digest), None


def parse_loop_log(text):
    stats = {}
    startup_sec = None
    for match in STATS_RE.finditer(text):
        startup_sec = float(match.group("startupSec"))
        bucket = match.group("bucket")
        entry = {"samples": int(match.group("samples"))}
        if match.group("avgMs") is not None:
            entry.update({
                "avgMs": float(match.group("avgMs")),
                "avgFps": float(match.group("avgFps")),
                "p50Ms": float(match.group("p50Ms")),
                "p95Ms": float(match.group("p95Ms")),
                "p99Ms": float(match.group("p99Ms")),
                "onePctLowFps": float(match.group("onePctLowFps")),
                "maxMs": float(match.group("maxMs")),
            })
        stats[bucket] = entry

    pass_info = None
    m_pass = PASS_RE.search(text)
    if m_pass:
        pass_info = {
            "loops": int(m_pass.group("loops")),
            "elapsedSec": float(m_pass.group("elapsedSec")),
            "targetSec": float(m_pass.group("targetSec")),
            "dummyHits": int(m_pass.group("dummyHits")),
            "qualityChanges": int(m_pass.group("qualityChanges")),
            "shots": int(m_pass.group("shots")),
            "profileId": m_pass.group("profileId"),
            "desktopId": m_pass.group("desktopId"),
        }
    return startup_sec, stats, pass_info


def slow_frames(text):
    """Keep individual outliers visible alongside averages and percentiles."""
    frames = []
    for line in text.splitlines():
        if "LOOPPLAY SLOW " not in line:
            continue
        data = dict(re.findall(r"(\w+)=([a-z]+|[\d.]+)", line.split("LOOPPLAY SLOW ", 1)[1]))
        try:
            row = {"loop": int(data["loop"]), "stage": int(data["stage"]), "panel": data["panel"]}
            for key in ("wallMs", "gameMs", "gameWaitMs", "renderMs", "renderWaitMs", "gpuMs"):
                row[key] = float(data[key])
        except (KeyError, ValueError):
            continue
        frames.append(row)
    if frames:
        source = (ROOT / "Calyx/Source/Calyx/CalyxLoopPlayCheck.cpp").read_text(encoding="utf-8")
        body = source.split("enum class EStage : uint8", 1)[-1].split("};", 1)[0]
        labels = re.findall(r"^\s*(\w+)(?:\s*=\s*0)?,", body, flags=re.MULTILINE)
        for row in frames:
            row["stageName"] = labels[row["stage"]] if 0 <= row["stage"] < len(labels) else "unknown"
    return sorted(frames, key=lambda row: row["wallMs"], reverse=True)


def verify_endpoints_audit(out):
    ep_path = Path(out) / "endpoints.json"
    if not ep_path.is_file():
        return None, f"missing LocalRuntime endpoint audit: {ep_path}"
    data = json.loads(ep_path.read_text(encoding="utf-8", errors="replace"))
    if data.get("samples", 0) <= 0:
        return data, f"LocalRuntime recorded 0 endpoint samples in {ep_path}"
    bad = []
    for rec in data.get("bound", []):
        if len(rec) < 4 or not ipaddress.ip_address(rec[2]).is_loopback:
            bad.append(rec)
    if bad:
        return data, f"non-loopback socket(s) observed in {ep_path}: {bad}"
    return data, None


def verify_memory_audit(out):
    mem_path = Path(out) / "memory.json"
    if not mem_path.is_file():
        return None, f"missing LocalRuntime memory audit: {mem_path}"
    data = json.loads(mem_path.read_text(encoding="utf-8", errors="replace"))
    if data.get("minCommitHeadroomMiB") is None:
        return data, f"missing minCommitHeadroomMiB in {mem_path}"
    return data, None


def verify_isolated_sqlite(db_file, snapshot_dir):
    if not db_file.is_file() or db_file.stat().st_size == 0:
        return None, f"isolated profile DB missing or empty: {db_file}"
    try:
        from profile_backup import backup_database
    except ImportError:
        sys.path.insert(0, str(ROOT / "scripts"))
        from profile_backup import backup_database

    snapshot_dir.mkdir(parents=True, exist_ok=True)
    snap_db = snapshot_dir / "Reach.sqlite"
    backup_database(db_file, snap_db)
    conn = sqlite3.connect(snap_db.resolve().as_uri() + "?mode=ro", uri=True)
    try:
        cur = conn.cursor()
        active_sessions = cur.execute("SELECT COUNT(*) FROM sessions WHERE revoked_at IS NULL;").fetchone()[0]
        if active_sessions != 0:
            return None, f"active profile session left open after clean sign-out (count={active_sessions})"
        acct = cur.execute("SELECT id, local_slot FROM accounts WHERE local_slot = ?;", (TARGET_SLOT,)).fetchone()
        if not acct:
            return None, f"missing Slot {TARGET_SLOT} account row in isolated SQLite DB"
        ch = cur.execute(
            "SELECT name, revision FROM characters WHERE account_id = ?;",
            (acct[0],),
        ).fetchone()
        if not ch or ch[0] != TARGET_SEEKER_NAME:
            return None, f"Slot {TARGET_SLOT} character row mismatch: got={ch!r}, expected={TARGET_SEEKER_NAME!r}"
        return {"slot": TARGET_SLOT, "name": ch[0], "revision": ch[1], "activeSessions": active_sessions}, None
    finally:
        conn.close()


def build_launch_args(profile_id, desktop_id, seconds, max_fps, shots_dir):
    exec_cmds = f"t.MaxFPS {max_fps},t.IdleWhenNotForeground 0" if max_fps > 0 else "t.MaxFPS 0,t.IdleWhenNotForeground 0"
    args = [
        "/Game/Calyx/Clearing",
        "-game",
        "-RenderOffscreen",
        "-windowed",
        "-ForceRes",
        f"-ResX={EXPECTED_WIDTH}",
        f"-ResY={EXPECTED_HEIGHT}",
        "-notracethreading",
        "-CalyxProfiles",
        "-CalyxLoopPlay",
        f"-CalyxProfileTest={profile_id}",
        f"-CalyxDesktopTest={desktop_id}",
        f"-CalyxLoopPlaySeconds={seconds:.1f}",
        f"-ExecCmds={exec_cmds}",
    ]
    if shots_dir is not None:
        args.append(f"-CalyxLoopPlayShots={shots_dir}")
    return args


def run(seconds=0.0, profile_id=None, desktop_id=None, max_fps=60, shots=True, clean=False, timeout=None):
    if seconds < 0.0 or seconds > 3600.0:
        raise ValueError(f"--seconds must be within [0, 3600], got {seconds}")
    if max_fps < 0 or max_fps > 1000:
        raise ValueError(f"--max-fps must be within [0, 1000], got {max_fps}")

    stamp_compact = time.strftime("%Y%m%d%H%M%S")
    pid = os.getpid()
    if profile_id is None:
        profile_id = f"lpprof{stamp_compact}{pid}"
    if desktop_id is None:
        desktop_id = f"lpdsk{stamp_compact}{pid}"
    validate_alnum_id(profile_id, "--profile-id")
    validate_alnum_id(desktop_id, "--desktop-id")

    db_dir = ROOT / "Calyx" / "Saved" / "ProfileTests" / profile_id
    db_file = db_dir / "Reach.sqlite"
    prefs_dir = ROOT / "Calyx" / "Saved" / "DesktopTests" / desktop_id
    prefs_file = prefs_dir / "Preferences.ini"
    if db_dir.exists():
        raise RuntimeError(f"Isolated profile test directory already exists: {db_dir}. Use a unique --profile-id.")
    if prefs_dir.exists():
        raise RuntimeError(f"Isolated desktop test directory already exists: {prefs_dir}. Use a unique --desktop-id.")

    protected = real_protected_paths(ROOT)
    before_fp = snapshot_fingerprints(protected)

    out = ROOT / "results" / time.strftime("loop-play-%Y%m%d-%H%M%S")
    out.mkdir(parents=True, exist_ok=False)
    run_started = time.time()

    if timeout is None:
        timeout = max(240, int(seconds) + 360)

    mode_label = f"timed soak ({seconds:.0f}s target)" if seconds > 0 else "short single-loop"
    print(f"Mode:           {mode_label} [SYNTHETIC OFFSCREEN EDITOR]", flush=True)
    print(f"Report:         {out}", flush=True)
    print(f"ProfileTestId:  {profile_id} -> {db_file}", flush=True)
    print(f"DesktopTestId:  {desktop_id} -> {prefs_file}", flush=True)
    print(f"MaxFPS cap:     {max_fps if max_fps > 0 else 'uncapped'}  Timeout: {timeout}s  Shots: {shots}", flush=True)

    args = build_launch_args(
        profile_id=profile_id,
        desktop_id=desktop_id,
        seconds=seconds,
        max_fps=max_fps,
        shots_dir=out if shots else None,
    )

    with LocalRuntime(out, drawn=1, plain=0) as rt:
        game = rt.start("loopplay", args, render=True, sound=False)
        rt.until(
            lambda: game.poll() is not None,
            timeout,
            f"Offscreen play-loop check timed out after {timeout}s, see {out / 'loopplay.log'}",
        )

    log_path = out / "loopplay.log"
    text = log_path.read_text(encoding="utf-8", errors="replace") if log_path.is_file() else ""
    lines = text.splitlines()

    for line in lines:
        if any(tok in line for tok in ("LOOPPLAY ", "LogCalyx: Error:", "Ensure condition failed", "Fatal error:")):
            print(line.split("LogCalyx: ")[-1], flush=True)

    faults = []
    if game.returncode != 0:
        faults.append(f"process exited with code {game.returncode}")

    for bad in BAD_LOG_TOKENS:
        for line in lines:
            if bad in line:
                faults.append(f"log error: {line.strip()}")
                break

    for token in REQUIRED_MILESTONES:
        if token not in text:
            faults.append(f"missing milestone: {token.strip()}")

    if shots:
        for token in SHOT_MILESTONES:
            if token not in text:
                faults.append(f"missing shot milestone: {token.strip()}")

    startup_sec, fps_stats, pass_info = parse_loop_log(text)
    if pass_info is None:
        faults.append("missing or malformed LOOPPLAY PASS summary line")
    else:
        if pass_info["loops"] < 1:
            faults.append(f"expected loops >= 1, got {pass_info['loops']}")
        if pass_info["dummyHits"] < pass_info["loops"]:
            faults.append(f"expected dummyHits >= loops ({pass_info['loops']}), got {pass_info['dummyHits']}")
        if pass_info["qualityChanges"] < pass_info["loops"] * 4:
            faults.append(f"expected qualityChanges >= {pass_info['loops'] * 4}, got {pass_info['qualityChanges']}")
        if seconds > 0 and pass_info["elapsedSec"] + 0.5 < seconds:
            faults.append(f"elapsedSec={pass_info['elapsedSec']:.1f}s finished shorter than target {seconds:.1f}s")
        expected_shot_count = len(EXPECTED_SHOTS) if shots else 0
        if pass_info["shots"] != expected_shot_count:
            faults.append(f"expected shots={expected_shot_count}, got {pass_info['shots']}")

    for required_bucket in ("hud_open", "hud_hidden", "panels_open", "all_warm"):
        bucket_data = fps_stats.get(required_bucket)
        if not bucket_data or bucket_data.get("samples", 0) <= 0:
            faults.append(f"missing warm FPS stats for bucket '{required_bucket}'")

    if not prefs_file.is_file() or prefs_file.stat().st_size == 0:
        faults.append(f"isolated prefs file missing or empty: {prefs_file}")
    else:
        prefs_text = prefs_file.read_text(encoding="utf-8", errors="replace")
        for expected_line in REQUIRED_PREFS_LINES:
            if expected_line not in prefs_text:
                faults.append(f"isolated prefs missing '{expected_line}'")

    sqlite_info, sqlite_err = verify_isolated_sqlite(db_file, out / "db_inspect")
    if sqlite_err:
        faults.append(sqlite_err)

    endpoints_info, ep_err = verify_endpoints_audit(out)
    if ep_err:
        faults.append(ep_err)

    memory_info, mem_err = verify_memory_audit(out)
    if mem_err:
        faults.append(mem_err)

    after_fp = snapshot_fingerprints(protected)
    tampered = find_tampered_paths(before_fp, after_fp)
    if tampered:
        faults.append(f"real user/config file(s) modified during test: {tampered}")

    shot_summary = {}
    if shots:
        digests = {}
        for name in EXPECTED_SHOTS:
            info, err = validate_png(out / name, run_started)
            if err:
                faults.append(err)
            else:
                w, h, size, digest = info
                shot_summary[name] = {"width": w, "height": h, "bytes": size, "sha256": digest}
                print(f"PNG OK: {name} ({w}x{h}, {size} bytes)", flush=True)
                if digest in digests:
                    faults.append(f"{name}: identical pixel digest to {digests[digest]} (frozen capture)")
                digests[digest] = name

    summary = {
        "passed": len(faults) == 0,
        "syntheticScope": SYNTHETIC_LABEL,
        "config": {
            "secondsTarget": seconds,
            "maxFpsCap": max_fps,
            "resolution": [EXPECTED_WIDTH, EXPECTED_HEIGHT],
            "shotsEnabled": shots,
            "profileTestId": profile_id,
            "desktopTestId": desktop_id,
        },
        "startupSec": startup_sec,
        "run": pass_info,
        "warmFrameRate": fps_stats,
        "framesOver50Ms": slow_frames(text),
        "sqlite": sqlite_info,
        "memory": memory_info,
        "endpoints": endpoints_info,
        "screenshots": shot_summary,
        "faults": faults,
    }
    (out / "summary.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")

    if faults:
        raise SystemExit(
            "Offscreen play-loop check failed:\n  - " + "\n  - ".join(faults) + f"\nLogs & summary in: {out}"
        )

    if clean:
        if db_dir.is_dir():
            shutil.rmtree(db_dir)
        if prefs_dir.is_dir():
            shutil.rmtree(prefs_dir)
        print(f"Cleaned isolated test dirs: {db_dir} and {prefs_dir}", flush=True)

    print(
        f"Offscreen play-loop check PASSED [SYNTHETIC OFFSCREEN]: "
        f"loops={pass_info['loops']} elapsed={pass_info['elapsedSec']:.1f}s "
        f"hud_open_avg={fps_stats['hud_open']['avgFps']:.1f}fps "
        f"hud_open_p99={fps_stats['hud_open']['p99Ms']:.2f}ms "
        f"hud_hidden_avg={fps_stats['hud_hidden']['avgFps']:.1f}fps "
        f"shots={len(shot_summary)} report={out}",
        flush=True,
    )
    return summary


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument(
        "--seconds",
        type=float,
        default=0.0,
        help="Target loop duration in seconds (0 = short 1-loop test, 900 = 15-minute soak; default: 0)",
    )
    parser.add_argument(
        "--profile-id",
        default=None,
        help="Optional unique alphanumeric ID for -CalyxProfileTest=<id> (default: auto-generated)",
    )
    parser.add_argument(
        "--desktop-id",
        default=None,
        help="Optional unique alphanumeric ID for -CalyxDesktopTest=<id> (default: auto-generated)",
    )
    parser.add_argument(
        "--max-fps",
        type=int,
        default=60,
        help="Rendered frame cap passed to t.MaxFPS (0 = uncapped headroom pass; default: 60)",
    )
    parser.add_argument(
        "--no-shots",
        action="store_true",
        help="Skip the 7 Loop-1 panel screenshots (useful for pure frame-pacing soak)",
    )
    parser.add_argument(
        "--clean",
        action="store_true",
        help="Delete isolated Saved/ProfileTests/<id> and Saved/DesktopTests/<id> after a passing run",
    )
    parser.add_argument(
        "--timeout",
        type=int,
        default=None,
        help="Bounded process timeout in seconds (default: max(240, seconds + 360))",
    )
    opts = parser.parse_args()
    run(
        seconds=opts.seconds,
        profile_id=opts.profile_id,
        desktop_id=opts.desktop_id,
        max_fps=opts.max_fps,
        shots=not opts.no_shots,
        clean=opts.clean,
        timeout=opts.timeout,
    )
