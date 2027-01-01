"""Isolated unit tests for experience_report.py (pure Python + tempfile, no UE or live saves)."""
from __future__ import annotations

from contextlib import redirect_stdout
import io
import json
import unittest

import experience_report as er
import test_shard_report


class TestExperienceReport(unittest.TestCase):
    """Uses the small save of the shard report's tests, where a row is: minute, action, xp, shards, salvage, summary."""
    setUp = test_shard_report.TestShardReport.setUp
    save = test_shard_report.TestShardReport.log

    def log(self, *rows: tuple, xp: int | None = None, sign_out: str | None = None) -> None:
        self.save(*[(minute, action, total, 0, 0, summary) for minute, action, total, summary in rows],
                  purse=None if xp is None else (xp, 0, 0), sign_out=sign_out)

    def report(self) -> er.Report:
        report = er.Report()
        er.read_database(str(self.path), report)
        return report

    def test_gains_by_source_and_level(self) -> None:
        self.log(
            (2, "experience", 66, "xp:0:66 gain:kill.hound:2:1:66"),
            (3, "award", 66, "from:hound"),
            (5, "job_turnin", 566, "xp:66:566 gain:job.1:1:1:300 gain:landmark.dish:3:1:140 gain:gather.scrap:3:1:60"),
            (15, "experience", 626, "xp:566:626 gain:kill.hound:2:2:60"),
            sign_out="2027-01-01T07:20:00.000Z")
        report = self.report()
        got = {name: (flow.times, flow.amount) for name, flow in report.by_source.items()}
        job = er.job_titles()["1"]
        self.assertEqual(got, {"Machine: Scrap-Hound": (2, 126), f"Job: {job}": (1, 300), "Found: dish": (1, 140), "Gathering: scrap": (1, 60)})
        self.assertEqual(dict(report.by_kind), {"Machines": 126, "Jobs": 300, "Discoveries": 140, "Gathering": 60})
        self.assertEqual((report.by_level[1].amount, report.by_level[2].amount), (566, 60))
        self.assertEqual((report.seconds[1], report.seconds[2]), (5 * 60, 15 * 60))
        self.assertFalse(report.other)
        text = er.render(report)
        self.assertIn("All experience in these saves is explained", text)
        self.assertIn("all levels: 1,878", text)
        # Level 2 takes 1,100 and earned 60 in 15 minutes.
        self.assertEqual([line.split()[-1] for line in text.splitlines() if line.startswith("2 ")], ["275"])

    def test_an_upgraded_save_starts_at_the_upgrade(self) -> None:
        self.log(
            (2, "award", 900, "from:hound"),
            (10, "experience_rescale", 1709, "xp:900:1709"),
            (12, "experience", 1769, "xp:1709:1769 gain:kill.sower:3:3:60"))
        report = self.report()
        self.assertEqual(({name: flow.amount for name, flow in report.by_source.items()}, dict(report.other)), ({"Machine: Sower": 60}, {}))

    def test_a_seeker_written_by_a_check_is_not_a_fault(self) -> None:
        self.log((1, "create", 6050, ""), (2, "experience", 6130, "xp:6050:6130 gain:kill.hound:5:5:80"))
        report = self.report()
        self.assertEqual({name: flow.amount for name, flow in report.other.items()}, {er.MADE: 6050})
        self.assertNotIn("WARNING", er.render(report))

    def test_debug_changes_and_unexplained_ones_are_named(self) -> None:
        self.log(
            (2, "debug_menu", 1650, "xp:0:1650"),
            (3, "experience", 1710, "xp:1650:1710 gain:kill.hound:2:3:48"),  # twelve came from nowhere
            xp=1715)                                                         # and five more since
        report = self.report()
        self.assertEqual({name: (flow.times, flow.amount) for name, flow in report.other.items()}, {er.DEBUG: (1, 1650), er.UNLOGGED: (2, 17)})
        text = er.render(report)
        self.assertIn("WARNING: 2 change(s)", text)
        self.assertIn("+1,650", text)

    def test_experience_from_the_debug_menu_is_not_earned(self) -> None:
        self.log((2, "experience", 580, "xp:0:580 gain:debug_menu.xp:1:1:500 gain:kill.hound:2:1:80"))
        report = self.report()
        self.assertEqual({name: flow.amount for name, flow in report.other.items()}, {er.DEBUG: 500})
        self.assertEqual(sum(flow.amount for flow in report.by_source.values()), 80)
        self.assertNotIn("WARNING", er.render(report))

    def test_output_is_private_and_leaves_the_save_alone(self) -> None:
        self.log((2, "experience", 66, "xp:0:66 gain:kill.hound:2:1:66"))
        before = self.path.read_bytes()
        for flags in ([], ["--json"]):
            out = io.StringIO()
            with redirect_stdout(out):
                self.assertEqual(er.main([str(self.path), *flags]), 0)
            self.assertNotIn("Vesper", out.getvalue())
        self.assertEqual(json.loads(out.getvalue())["by_level"]["1"]["amount"], 66)
        self.assertEqual(self.path.read_bytes(), before)


if __name__ == "__main__":
    unittest.main()
