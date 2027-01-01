"""Isolated unit tests for shard_report.py (pure Python + tempfile, no UE or live saves)."""
from __future__ import annotations

from contextlib import closing, redirect_stdout
import io
import json
from pathlib import Path
import sqlite3
import tempfile
import unittest

import shard_report as sr
from test_profile_backup import _init_calyx_schema, _seed_slot


class TestShardReport(unittest.TestCase):
    def setUp(self) -> None:
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.path = Path(folder.name) / "Reach.sqlite"
        with closing(sqlite3.connect(self.path, isolation_level=None)) as db:
            _init_calyx_schema(db, wal=False)
            _seed_slot(db, slot=1, char_name="Vesper Reed", session_digest="a" * 64, xp=0, shards=0, salvage=0, revision=1)

    def log(self, *rows: tuple, purse: tuple[int, int, int] | None = None, sign_out: str | None = None) -> None:
        """Each row: minute, action, xp, shards, salvage, summary."""
        with closing(sqlite3.connect(self.path, isolation_level=None)) as db:
            for index, (minute, action, xp, shards, salvage, summary) in enumerate(rows):
                db.execute(
                    "INSERT INTO audit_log (created_utc, account_id, character_id, action, revision, xp, shards, salvage, item_count, summary) "
                    "VALUES (?, 'local_slot_01', 'local_char_01', ?, ?, ?, ?, ?, 4, ?);",
                    (f"2027-01-01T07:{minute:02d}:00.000Z", action, index + 2, xp, shards, salvage, summary))
            db.execute("UPDATE characters SET xp = ?, shards = ?, salvage = ?;", purse or rows[-1][2:5])
            if sign_out:
                db.execute("UPDATE sessions SET revoked_at = ?;", (sign_out,))

    def report(self) -> sr.Report:
        report = sr.Report()
        sr.read_database(str(self.path), report)
        return report

    def test_every_source_gets_its_own_line(self) -> None:
        self.log(
            (2, "award", 130, 40, 2, "shards:0:40 salvage:0:2 from:hound"),
            (4, "award", 260, 70, 3, ""),                                   # saved before machines were named
            (5, "job_turnin", 560, 90, 3, "turned_in:1:1 shards:70:90"),     # level 2 from here
            (6, "temper", 560, 80, 2, "shards:90:80 salvage:3:2"),
            (7, "buy", 560, 20, 2, "shards:80:20"),
            (8, "scrap", 560, 24, 3, "shards:20:24 salvage:2:3"),
            (9, "equip", 560, 24, 3, ""),
            (10, "town_give", 560, 4, 1, "shards:24:4 salvage:3:1"),
            (10, "award", 560, 504, 41, "shards:4:504 salvage:1:41 part_1:0:31 from:bellow_bull"),
            (11, "commission", 560, 204, 1, "shards:504:204 salvage:41:1 part_1:31:1"),
            (11, "retune", 560, 184, 0, "shards:204:184 salvage:1:0"),
            (11, "retune_choice", 560, 184, 0, "kept:new"),
            sign_out="2027-01-01T07:12:00.000Z")
        report = self.report()
        got = {name: (flow.times, flow.shards_in, flow.shards_out, flow.salvage_in, flow.salvage_out) for name, flow in report.by_source.items()}
        self.assertEqual(got, {
            "Machine: Scrap-Hound": (1, 40, 0, 2, 0),
            "Machine: not recorded (older save)": (1, 30, 0, 1, 0),
            "Job reward": (1, 20, 0, 0, 0),
            "Temper": (1, 0, 10, 0, 1),
            "Nell's shelf": (1, 0, 60, 0, 0),
            "Scrapping gear": (1, 4, 0, 1, 0),
            "Town project": (1, 0, 20, 0, 2),
            "Machine: Bellow-Bull": (1, 500, 0, 40, 0),
            "Nell's commissions": (1, 0, 300, 0, 40),
            "Retune": (1, 0, 20, 0, 1),  # The choice afterwards is free and gets no line.
        })
        self.assertEqual(report.parts, {"Bull valve": [31, 30]})
        self.assertIn("Bull valve: 31 from machines, 30 spent on commissions", sr.render(report))
        # The level a Seeker had while earning or paying, not the one it brought them to.
        self.assertEqual((report.by_level[1].shards_in, report.by_level[1].shards_out), (90, 0))
        self.assertEqual((report.by_level[2].shards_in, report.by_level[2].shards_out), (504, 410))
        self.assertEqual((report.seconds[1], report.seconds[2]), (5 * 60, 7 * 60))
        self.assertIn("Every shard in these saves is explained", sr.render(report))

    def test_shards_without_a_row_are_reported(self) -> None:
        self.log(
            (2, "award", 130, 40, 2, "shards:0:40 salvage:0:2 from:hound"),
            (3, "scrap", 130, 59, 2, "shards:50:59"),  # ten came from nowhere
            purse=(130, 60, 2))                         # and one more since
        lost = self.report().by_source[sr.UNLOGGED]
        self.assertEqual((lost.times, lost.shards_in), (2, 11))
        self.assertIn("WARNING", sr.render(self.report()))

    def test_a_world_that_stopped_does_not_count_as_play(self) -> None:
        self.log((10, "award", 130, 40, 2, "from:sower"), sign_out="2027-01-03T07:00:00.000Z")
        self.assertEqual(self.report().seconds[1], 10 * 60 + sr.QUIET_LIMIT_SEC)

    def test_output_is_private_and_leaves_the_save_alone(self) -> None:
        self.log((2, "award", 130, 40, 2, "from:fanear"))
        before = self.path.read_bytes()
        for flags in ([], ["--json"]):
            out = io.StringIO()
            with redirect_stdout(out):
                self.assertEqual(sr.main([str(self.path), *flags]), 0)
            self.assertNotIn("Vesper", out.getvalue())
        self.assertEqual(json.loads(out.getvalue())["by_source"]["Machine: Fanear"]["shards_in"], 40)
        self.assertEqual(self.path.read_bytes(), before)


if __name__ == "__main__":
    unittest.main()
