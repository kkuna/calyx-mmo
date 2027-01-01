"""Unit tests for net_traffic.py cumulative interval rate calculation (no UE required)."""
from __future__ import annotations

import json
from pathlib import Path
import unittest

from net_traffic import summarize_net_stats


class TestNetTraffic(unittest.TestCase):
    def test_empty_and_single_sample_never_invent_rates(self):
        self.assertIsNone(summarize_net_stats([]))

        one = [{
            "wall": 100.0, "inBps": 0, "outBps": 0,
            "inBytes": 4096, "outBytes": 8192, "inPkts": 10, "outPkts": 20, "inLost": 0, "outLost": 1,
        }]
        res = summarize_net_stats(one, players=20)
        self.assertIsNotNone(res)
        self.assertEqual(res["rateSource"], "unavailable")
        self.assertEqual(res["validSamples"], 1)
        self.assertEqual(res["intervals"], 0)
        self.assertEqual(res["inTotalBytes"], 4096)
        self.assertEqual(res["outTotalBytes"], 8192)
        self.assertIsNone(res["rateWindowSec"])
        self.assertIsNone(res["windowInBytes"])
        self.assertIsNone(res["windowOutBytes"])
        self.assertIsNone(res["meanInKiBps"])
        self.assertIsNone(res["meanOutKiBps"])
        self.assertIsNone(res["meanOutKiBpsPerClient"])
        self.assertIsNone(res["peakInKiBps"])
        self.assertIsNone(res["peakOutKiBps"])

    def test_window_vs_total_and_exact_wall_deltas(self):
        # Cumulative counters already have pre-GoTime startup bytes (100 KiB in, 200 KiB out).
        # Headless inBps/outBps are all 0 and must be ignored.
        samples = [
            {"wall": 1000.0, "inBps": 0, "outBps": 0, "inBytes": 100 * 1024, "outBytes": 200 * 1024, "inPkts": 100, "outPkts": 200, "inLost": 1, "outLost": 2},
            {"wall": 1002.0, "inBps": 0, "outBps": 0, "inBytes": 140 * 1024, "outBytes": 600 * 1024, "inPkts": 200, "outPkts": 500, "inLost": 2, "outLost": 3},
            {"wall": 1003.0, "inBps": 0, "outBps": 0, "inBytes": 170 * 1024, "outBytes": 900 * 1024, "inPkts": 260, "outPkts": 700, "inLost": 3, "outLost": 5},
        ]
        res = summarize_net_stats(samples, players=20)
        self.assertEqual(res["rateSource"], "cumulative_delta")
        self.assertEqual(res["validSamples"], 3)
        self.assertEqual(res["skippedSamples"], 0)
        self.assertEqual(res["intervals"], 2)
        # Totals include startup baseline.
        self.assertEqual(res["inTotalBytes"], 170 * 1024)
        self.assertEqual(res["outTotalBytes"], 900 * 1024)
        self.assertEqual(res["inTotalKiB"], 170.0)
        self.assertEqual(res["outTotalKiB"], 900.0)
        # Window covers only first -> last (3.0s: +70 KiB in, +700 KiB out).
        self.assertEqual(res["rateWindowSec"], 3.0)
        self.assertEqual(res["windowInBytes"], 70 * 1024)
        self.assertEqual(res["windowOutBytes"], 700 * 1024)
        self.assertEqual(res["windowInKiB"], 70.0)
        self.assertEqual(res["windowOutKiB"], 700.0)
        self.assertEqual(res["meanInKiBps"], round(70.0 / 3.0, 2))
        self.assertEqual(res["meanOutKiBps"], round(700.0 / 3.0, 2))
        self.assertEqual(res["meanOutKiBpsPerClient"], round((700.0 / 3.0) / 20.0, 2))
        # Interval 0->1: 20 KiB/s in, 200 KiB/s out. Interval 1->2: 30 KiB/s in, 300 KiB/s out.
        self.assertEqual(res["peakInKiBps"], 30.0)
        self.assertEqual(res["peakOutKiBps"], 300.0)
        self.assertEqual(res["peakOutIntervalSec"], 1.0)
        self.assertEqual(res["meanInPktsPerSec"], round(160.0 / 3.0, 1))
        self.assertEqual(res["meanOutPktsPerSec"], round(500.0 / 3.0, 1))

    def test_skips_non_monotonic_duplicate_and_malformed_samples(self):
        samples = [
            {"wall": 10.0, "inBytes": 1024, "outBytes": 2048},
            {"wall": 10.0, "inBytes": 2048, "outBytes": 4096},      # duplicate wall -> skipped
            {"wall": 9.5, "inBytes": 3072, "outBytes": 6144},       # backward wall -> skipped
            {"wall": 11.0, "inBytes": 512, "outBytes": 4096},       # non-monotonic inBytes -> skipped
            {"wall": 11.5, "inBytes": True, "outBytes": 4096},      # bool value -> skipped
            {"wall": 12.0, "inBytes": 5120, "outBytes": 10240},     # valid: dt=2.0s, +4 KiB in, +8 KiB out
        ]
        res = summarize_net_stats(samples, players=4)
        self.assertEqual(res["samples"], 6)
        self.assertEqual(res["validSamples"], 2)
        self.assertEqual(res["skippedSamples"], 4)
        self.assertEqual(res["intervals"], 1)
        self.assertEqual(res["rateWindowSec"], 2.0)
        self.assertEqual(res["meanInKiBps"], 2.0)
        self.assertEqual(res["meanOutKiBps"], 4.0)
        self.assertEqual(res["meanOutKiBpsPerClient"], 1.0)

    def test_micro_interval_does_not_inflate_peak_rate(self):
        samples = [
            {"wall": 50.000, "inBytes": 0, "outBytes": 0},
            {"wall": 51.000, "inBytes": 10 * 1024, "outBytes": 100 * 1024},
            # Tiny 10 ms tick delta with 10 KiB burst would look like 1000 KiB/s without min_peak_dt_sec.
            {"wall": 51.010, "inBytes": 11 * 1024, "outBytes": 110 * 1024},
        ]
        res = summarize_net_stats(samples, players=10)
        self.assertEqual(res["peakOutKiBps"], 100.0)
        self.assertEqual(res["peakOutIntervalSec"], 1.0)
        self.assertEqual(res["rateWindowSec"], 1.01)
        self.assertEqual(res["meanOutKiBps"], round(110.0 / 1.01, 2))

    def test_redrock_group20_a_local_run_readonly(self):
        # Verify directly against the recorded local run without modifying results/.
        server_jsonl = next(
            (
                p / "results" / "redrock-group20-a" / "server.jsonl"
                for p in Path(__file__).resolve().parents
                if (p / "results" / "redrock-group20-a" / "server.jsonl").is_file()
            ),
            None,
        )
        if server_jsonl is None:
            self.skipTest("local run results/redrock-group20-a/server.jsonl not present")
        net_stats = [
            json.loads(line)
            for line in server_jsonl.read_text(encoding="utf-8", errors="replace").splitlines()
            if '"ev":"net_stats"' in line
        ]
        res = summarize_net_stats(net_stats, players=20)
        self.assertIsNotNone(res)
        self.assertEqual(res["rateSource"], "cumulative_delta")
        self.assertEqual(res["samples"], 17)
        self.assertEqual(res["validSamples"], 17)
        self.assertEqual(res["skippedSamples"], 0)
        self.assertEqual(res["intervals"], 16)
        self.assertAlmostEqual(res["rateWindowSec"], 14.784, places=3)
        # Window delta excludes pre-GoTime startup bytes (490,577 out / 270,892 in).
        self.assertEqual(res["windowOutBytes"], 4246775 - 490577)
        self.assertEqual(res["windowInBytes"], 966504 - 270892)
        self.assertEqual(res["outTotalBytes"], 4246775)
        self.assertEqual(res["inTotalBytes"], 966504)
        self.assertGreater(res["meanOutKiBps"], 240.0)
        self.assertGreater(res["peakOutKiBps"], 370.0)
        self.assertGreater(res["meanInKiBps"], 40.0)


if __name__ == "__main__":
    unittest.main()
