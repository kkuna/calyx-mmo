"""Pure-Python unit tests for check_loop_play.py (never launches Unreal or touches real data)."""
import json
from pathlib import Path
import struct
import tempfile
import time
import unittest

import check_loop_play as clp


def _make_fake_png(width, height, payload=b"x" * 26000):
    ihdr = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    return (
        clp.PNG_SIGNATURE
        + struct.pack(">I", len(ihdr))
        + b"IHDR"
        + ihdr
        + b"\x00\x00\x00\x00"
        + payload
        + clp.PNG_IEND_TRAILER
    )


class TestCheckLoopPlay(unittest.TestCase):
    def test_keep_long_stalls_and_label_menu_stage(self):
        line = "LOOPPLAY SLOW loop=7 stage=1 panel=profile wallMs={} gameMs=2.2 gameWaitMs=1.0 renderMs=3.0 renderWaitMs=0.1 gpuMs=5.1"
        rows = clp.slow_frames("\n".join((line.format("55.20"), "LOOPPLAY SLOW loop=3", line.format("6300.15"))))
        self.assertEqual([r["wallMs"] for r in rows], [6300.15, 55.2])
        self.assertEqual(rows[0]["stageName"], "ChooseSelectSlot2")
        self.assertEqual(rows[0]["panel"], "profile")
        self.assertEqual(clp.slow_frames("LOOPPLAY PASS"), [])

    def test_validate_alnum_id(self):
        self.assertEqual(clp.validate_alnum_id("lp20270101", "--profile-id"), "lp20270101")
        for bad in ("", "abc", "../escape", "has space", "bad-dash", "a" * 41):
            with self.assertRaises(ValueError):
                clp.validate_alnum_id(bad, "--profile-id")

    def test_build_launch_args_isolated_and_repeatable(self):
        args = clp.build_launch_args("prof1234", "desk5678", 900.0, 60, Path("C:/tmp/shots"))
        self.assertIn("-RenderOffscreen", args)
        self.assertIn("-CalyxProfiles", args)
        self.assertIn("-CalyxLoopPlay", args)
        self.assertIn("-CalyxProfileTest=prof1234", args)
        self.assertIn("-CalyxDesktopTest=desk5678", args)
        self.assertIn("-CalyxLoopPlaySeconds=900.0", args)
        self.assertIn("-CalyxLoopPlayShots=C:\\tmp\\shots", args)
        self.assertNotIn("-CalyxDesktopShots=C:\\tmp\\shots", args)
        self.assertNotIn("-CalyxWardrobeShots=C:\\tmp\\shots", args)
        self.assertNotIn("-CalyxLocalGuests", args)

        no_shots = clp.build_launch_args("prof1234", "desk5678", 0.0, 0, None)
        self.assertIn("-CalyxLoopPlaySeconds=0.0", no_shots)
        self.assertIn("-ExecCmds=t.MaxFPS 0,t.IdleWhenNotForeground 0", no_shots)
        self.assertFalse(any(a.startswith("-CalyxLoopPlayShots=") for a in no_shots))

    def test_parse_loop_log_stats_and_pass(self):
        sample = "\n".join([
            "LogCalyx: Display: LOOPPLAY STATS startupSec=4.25 bucket=hud_open samples=180 avgMs=16.50 avgFps=60.6 p50Ms=16.40 p95Ms=17.10 p99Ms=18.20 onePctLowFps=54.9 maxMs=19.80",
            "LogCalyx: Display: LOOPPLAY STATS startupSec=4.25 bucket=hud_hidden samples=175 avgMs=16.20 avgFps=61.7 p50Ms=16.10 p95Ms=16.90 p99Ms=17.40 onePctLowFps=57.5 maxMs=18.10",
            "LogCalyx: Display: LOOPPLAY PASS synthetic_offscreen=1 loops=22 elapsedSec=904.3 targetSec=900.0 dummyHits=22 qualityChanges=88 shots=7 profileId=lpprof1234 desktopId=lpdsk5678",
        ])
        startup, stats, pass_info = clp.parse_loop_log(sample)
        self.assertAlmostEqual(startup, 4.25)
        self.assertEqual(stats["hud_open"]["samples"], 180)
        self.assertAlmostEqual(stats["hud_open"]["p99Ms"], 18.20)
        self.assertAlmostEqual(stats["hud_hidden"]["onePctLowFps"], 57.5)
        self.assertEqual(pass_info["loops"], 22)
        self.assertEqual(pass_info["qualityChanges"], 88)
        self.assertEqual(pass_info["profileId"], "lpprof1234")

    def test_tamper_detection_and_audits(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            real_file = root / "Preferences.ini"
            real_file.write_text("orig", encoding="utf-8")
            before = clp.snapshot_fingerprints([real_file, root / "missing.sqlite"])
            self.assertEqual(clp.find_tampered_paths(before, clp.snapshot_fingerprints([real_file, root / "missing.sqlite"])), [])

            real_file.write_text("mutated-content", encoding="utf-8")
            after = clp.snapshot_fingerprints([real_file, root / "missing.sqlite"])
            self.assertEqual(clp.find_tampered_paths(before, after), [str(real_file)])

            (root / "endpoints.json").write_text(json.dumps({
                "samples": 5,
                "bound": [["loopplay", "udp", "127.0.0.1", 17857]],
            }), encoding="utf-8")
            _, err = clp.verify_endpoints_audit(root)
            self.assertIsNone(err)

            (root / "endpoints.json").write_text(json.dumps({
                "samples": 5,
                "bound": [["loopplay", "tcp", "0.0.0.0", 9999]],
            }), encoding="utf-8")
            _, bad_err = clp.verify_endpoints_audit(root)
            self.assertIsNotNone(bad_err)

            (root / "memory.json").write_text(json.dumps({
                "minCommitHeadroomMiB": 4096,
                "peakPrivateMiB": {"loopplay": 2100},
            }), encoding="utf-8")
            mem, mem_err = clp.verify_memory_audit(root)
            self.assertIsNone(mem_err)
            self.assertEqual(mem["minCommitHeadroomMiB"], 4096)

            shot = root / "01_choose.png"
            shot.write_bytes(_make_fake_png(1600, 900))
            info, png_err = clp.validate_png(shot, time.time() - 5.0)
            self.assertIsNone(png_err)
            self.assertEqual(info[:2], (1600, 900))


if __name__ == "__main__":
    unittest.main()
