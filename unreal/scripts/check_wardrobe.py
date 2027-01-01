"""Single-process standalone desktop visual & interactive UI check for Part 6 character/wardrobe panel.

Launches ONE private NM_Standalone Unreal 5.9 offscreen desktop client (1600x900) through
scripts/local_runtime.py using an isolated test SQLite database under
Calyx/Saved/ProfileTests/<uniqueAlnum>/Reach.sqlite (never touches the user's real profile DB
and never starts guest networking).

Verifies real local UI keyboard controls + Slate text entry across:
  1. Choose slot panel (keyboard navigation -> Slot 2, capture 01_choose.png)
  2. Create Seeker panel (blur auto-focused name, step Kin presets & individual traits,
     turn preview camera, zoom portrait, focus & type Seeker name via Slate, capture 02_create.png,
     commit with Enter -> verify Playing state & exact committed look/name)
  3. Character & Inventory sheet (C open/close, I bag focus, live Copper Guards draft preview +
     R revert + re-preview capture 03_sheet_draft.png, Enter commit Copper Guards & Reed Crown,
     H hide-helmet round-trip, verify Armor/Power/Bag/Revision changes, capture 04_sheet_equipped.png)
  4. Close sheet with Escape, verify ordinary gameplay movement stays active, capture 05_play.png
"""
import argparse
import hashlib
import os
from pathlib import Path
import re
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

EXPECTED_SHOTS = (
    "01_choose.png",
    "02_create.png",
    "03_sheet_draft.png",
    "04_sheet_equipped.png",
    "05_play.png",
)

REQUIRED_MILESTONES = (
    "WARDROBECHECK MILESTONE choose_captured",
    "WARDROBECHECK MILESTONE create_opened",
    "WARDROBECHECK MILESTONE create_turned",
    "WARDROBECHECK MILESTONE create_named",
    "WARDROBECHECK MILESTONE create_captured",
    "WARDROBECHECK MILESTONE playing_verified",
    "WARDROBECHECK MILESTONE sheet_c_toggle_ok",
    "WARDROBECHECK MILESTONE draft_preview_revert_ok",
    "WARDROBECHECK MILESTONE sheet_draft_captured",
    "WARDROBECHECK MILESTONE gloves_committed",
    "WARDROBECHECK MILESTONE crown_committed",
    "WARDROBECHECK MILESTONE hide_helmet_roundtrip_ok",
    "WARDROBECHECK MILESTONE sheet_equipped_captured",
    "WARDROBECHECK MILESTONE sheet_closed_escape",
    "WARDROBECHECK MILESTONE gameplay_controls_ok",
    "WARDROBECHECK MILESTONE play_captured",
    "WARDROBECHECK PASS ",
)


def _validate_png(path, run_started):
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


def run(test_id=None, timeout=150):
    if test_id is None:
        test_id = f"wui{time.strftime('%Y%m%d%H%M%S')}{os.getpid()}"
    if not re.fullmatch(r"[A-Za-z0-9]{4,40}", test_id):
        raise ValueError(f"--test-id must be 4..40 ASCII alphanumeric characters, got {test_id!r}")

    db_dir = ROOT / "Calyx" / "Saved" / "ProfileTests" / test_id
    db_file = db_dir / "Reach.sqlite"
    if db_dir.exists():
        raise RuntimeError(f"Isolated profile test directory already exists: {db_dir}. Use a unique --test-id.")

    out = ROOT / "results" / time.strftime("wardrobe-%Y%m%d-%H%M%S")
    out.mkdir(parents=True, exist_ok=False)
    run_started = time.time()

    print(f"Report:      {out}", flush=True)
    print(f"TestId:      {test_id}", flush=True)
    print(f"Isolated DB: {db_file}", flush=True)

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
        f"-CalyxProfileTest={test_id}",
        f"-CalyxWardrobeShots={out}",
        "-ExecCmds=t.MaxFPS 60,t.IdleWhenNotForeground 0",
    ]

    with LocalRuntime(out) as rt:
        game = rt.start("wardrobe", args, render=True)
        rt.until(lambda: game.poll() is not None, timeout, f"Wardrobe UI check timed out after {timeout}s, see {out / 'wardrobe.log'}")

    log_path = out / "wardrobe.log"
    text = log_path.read_text(encoding="utf-8", errors="replace") if log_path.is_file() else ""
    lines = text.splitlines()

    for line in lines:
        if any(tok in line for tok in ("WARDROBECHECK ", "LogCalyx: Error:", "Ensure condition failed", "Fatal error:")):
            print(line.split("LogCalyx: ")[-1], flush=True)

    faults = []
    if game.returncode != 0:
        faults.append(f"process exited with code {game.returncode}")

    for bad in ("WARDROBECHECK FAIL", "LogCalyx: Error:", "Ensure condition failed", "Fatal error:"):
        for line in lines:
            if bad in line:
                faults.append(f"log error: {line.strip()}")
                break

    for token in REQUIRED_MILESTONES:
        if token not in text:
            faults.append(f"missing milestone: {token.strip()}")

    if not db_file.is_file() or db_file.stat().st_size == 0:
        faults.append(f"isolated test DB missing or empty: {db_file}")

    digests = {}
    for name in EXPECTED_SHOTS:
        info, err = _validate_png(out / name, run_started)
        if err:
            faults.append(err)
        else:
            w, h, size, digest = info
            print(f"PNG OK: {name} ({w}x{h}, {size} bytes)", flush=True)
            if digest in digests:
                faults.append(f"{name}: identical pixel digest to {digests[digest]} (frozen capture)")
            digests[digest] = name

    if faults:
        raise SystemExit(
            "Wardrobe UI check failed:\n  - " + "\n  - ".join(faults) + f"\nLogs & captures in: {out}"
        )

    print(f"Wardrobe UI check passed ({len(EXPECTED_SHOTS)} PNGs verified): {out}", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument(
        "--test-id",
        default=None,
        help="Optional unique alphanumeric ID for -CalyxProfileTest=<id> (default: auto-generated)",
    )
    parser.add_argument(
        "--timeout",
        type=int,
        default=150,
        help="Bounded process timeout in seconds (default: 150)",
    )
    opts = parser.parse_args()
    run(test_id=opts.test_id, timeout=opts.timeout)
