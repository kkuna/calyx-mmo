"""Where Metal Shards come from and where they go, read from a Calyx profile database.

    python scripts/shard_report.py <Reach.sqlite> [more.sqlite ...] [--json]

Every saved change to a Seeker writes one audit_log row with the new totals, so the difference between two rows of one
Seeker is what that action paid or cost. The report checks that chain: shards that no row explains are listed as
"not in the log". Databases are opened read-only, and Seekers are shown by slot number only.

Play time is the time between a Seeker's own sign-in, saved actions and sign-out. Any quiet stretch counts for at most
15 minutes, which also covers a world that stopped without signing anyone out.
"""
from __future__ import annotations

import argparse
from bisect import bisect_right
from collections import defaultdict
from contextlib import closing
from dataclasses import asdict, dataclass, field
from datetime import datetime
import json
import re
import sys

from check_bull_save import LEVEL_XP_TABLE
from profile_backup import ProfileBackupError, _open_readonly, _validate_input_db_path

QUIET_LIMIT_SEC = 15 * 60
RATE_MIN_SEC = 10 * 60  # A rate from a few scripted minutes would only mislead.
MACHINES = {"hound": "Scrap-Hound", "sower": "Sower", "fanear": "Fanear", "bellow_bull": "Bellow-Bull"}
ACTIONS = {
    "create": "Starting purse",
    "job_turnin": "Job reward",
    "scrap": "Scrapping gear",
    "buy": "Nell's shelf",
    "temper": "Temper",
    "retune": "Retune",
    "craft": "Recipes",
    "gather": "Gathering",
    "town_give": "Town project",
    "commission": "Nell's commissions",
    "debug_menu": "Debug menu",
    "debug_town_reset": "Debug menu: town reset",
}
PARTS = {"1": "Bull valve"}  # CalyxCommission.cpp
UNLOGGED = "Not in the log"


@dataclass
class Flow:
    times: int = 0
    shards_in: int = 0
    shards_out: int = 0
    salvage_in: int = 0
    salvage_out: int = 0

    def add(self, shards: int, salvage: int) -> None:
        self.times += 1
        self.shards_in += max(0, shards)
        self.shards_out += max(0, -shards)
        self.salvage_in += max(0, salvage)
        self.salvage_out += max(0, -salvage)


@dataclass
class Report:
    seekers: int = 0
    by_source: dict[str, Flow] = field(default_factory=lambda: defaultdict(Flow))
    parts: dict[str, list[int]] = field(default_factory=lambda: defaultdict(lambda: [0, 0]))  # from machines, spent at the forge
    by_level: dict[int, Flow] = field(default_factory=lambda: defaultdict(Flow))
    seconds: dict[int, float] = field(default_factory=lambda: defaultdict(float))


def level_of(xp: int) -> int:
    return max(1, bisect_right(LEVEL_XP_TABLE, xp))


def source_of(action: str, summary: str) -> str:
    """The name of the place the shards came from or went to."""
    if action == "award":
        found = re.search(r"(?:^| )from:(\S+)", summary)
        return f"Machine: {MACHINES.get(found[1], found[1])}" if found else "Machine: not recorded (older save)"
    return ACTIONS.get(action, f"Other: {action}")


def _seconds(text: str) -> float:
    return datetime.fromisoformat(text.replace("Z", "+00:00")).timestamp()


def add_play_time(seconds: dict[int, float], changes: dict[str, list[tuple[float, int]]], sessions: list[tuple]) -> None:
    """Share out each session over the levels its Seeker had. Changes: when something was saved, and the level from then on."""
    for account, issued, revoked in sessions:
        start = _seconds(issued)
        stop = _seconds(revoked) if revoked else float("inf")
        levels = changes.get(account, [])
        points = [(at, level) for at, level in levels if start <= at <= stop]
        level = next((level for at, level in reversed(levels) if at < start), 1)
        at = start
        for then, after in points + ([(stop, 0)] if revoked else []):
            seconds[level] += min(QUIET_LIMIT_SEC, max(0.0, then - at))
            at, level = then, after


def read_database(path: str, report: Report) -> None:
    source = _validate_input_db_path(path, "database")
    with closing(_open_readonly(source, 5000)) as db:
        db.execute("BEGIN;")
        rows = db.execute(
            "SELECT character_id, account_id, created_utc, action, revision, xp, shards, salvage, summary "
            "FROM audit_log ORDER BY id;").fetchall()
        purses = {row[0]: row[1:] for row in db.execute("SELECT id, account_id, xp, shards, salvage FROM characters;")}
        sessions = db.execute("SELECT account_id, issued_at, revoked_at FROM sessions ORDER BY issued_at;").fetchall()

    last: dict[str, tuple[int, int, int]] = {}  # xp, shards, salvage
    changes: dict[str, list[tuple[float, int]]] = defaultdict(list)  # when, and the level from then on
    for character, account, when, action, revision, xp, shards, salvage, summary in rows:
        before = last.get(character)
        if before is None:
            # An upgraded or hand-made save can start in the middle. What it already held was not earned here.
            old = re.search(r"(?:^| )shards:(\d+):", summary)
            before = (0, 0, 0) if action == "create" else (xp, int(old[1]), salvage) if old else None
        if before is not None:
            level = level_of(before[0])
            explained = re.search(r"(?:^| )shards:(\d+):(\d+)", summary)
            start = int(explained[1]) if explained else before[1]
            if start != before[1]:
                for flow in (report.by_source[UNLOGGED], report.by_level[level]):
                    flow.add(start - before[1], 0)
            shard_change, salvage_change = shards - start, salvage - before[2]
            if shard_change or salvage_change:
                for flow in (report.by_source[source_of(action, summary)], report.by_level[level]):
                    flow.add(shard_change, salvage_change)
        for part, had, has in re.findall(r"(?:^| )part_(\d+):(\d+):(\d+)", summary):
            report.parts[PARTS.get(part, f"Part {part}")][int(has) < int(had)] += abs(int(has) - int(had))
        last[character] = (xp, shards, salvage)
        changes[account].append((_seconds(when), level_of(xp)))

    for character, (_, xp, shards, salvage) in purses.items():
        report.seekers += 1
        known = last.get(character)
        if known and (known[1], known[2]) != (shards, salvage):
            for flow in (report.by_source[UNLOGGED], report.by_level[level_of(xp)]):
                flow.add(shards - known[1], salvage - known[2])

    add_play_time(report.seconds, changes, sessions)


def _table(head: tuple[str, ...], rows: list[tuple]) -> str:
    cells = [head, *[tuple(f"{value:,}" if isinstance(value, int) else str(value) for value in row) for row in rows]]
    wide = [max(len(row[i]) for row in cells) for i in range(len(head))]
    lines = ["  ".join(text.ljust(w) if i == 0 else text.rjust(w) for i, (text, w) in enumerate(zip(row, wide))) for row in cells]
    return "\n".join([lines[0], "  ".join("-" * w for w in wide), *lines[1:]])


def _total(flows) -> Flow:
    total = Flow()
    for flow in flows:
        for name, value in asdict(flow).items():
            setattr(total, name, getattr(total, name) + value)
    return total


def _per_hour(shards: int, seconds: float) -> str:
    return f"{shards * 3600 / seconds:,.0f}" if seconds >= RATE_MIN_SEC else "-"


def render(report: Report) -> str:
    def cells(flow: Flow) -> tuple[int, ...]:
        return flow.times, flow.shards_in, flow.shards_out, flow.salvage_in, flow.salvage_out

    ordered = sorted(report.by_source.items(), key=lambda it: (-it[1].shards_in, -it[1].shards_out, it[0]))
    total = _total(report.by_source.values())
    seconds = sum(report.seconds.values())
    earned = total.shards_in - report.by_source.get(ACTIONS["create"], Flow()).shards_in
    by_source = _table(("Source", "Times", "Shards in", "Shards out", "Salvage in", "Salvage out"),
                       [(name, *cells(flow)) for name, flow in ordered] + [("Total", *cells(total))])
    levels = sorted(set(report.by_level) | {level for level, spent in report.seconds.items() if spent >= 1})
    by_level = _table(("Level", "Minutes", "Shards in", "Shards out", "In per hour", "Out per hour"), [
        (str(level), f"{report.seconds[level] / 60:.1f}", report.by_level[level].shards_in, report.by_level[level].shards_out,
         _per_hour(report.by_level[level].shards_in, report.seconds[level]),
         _per_hour(report.by_level[level].shards_out, report.seconds[level])) for level in levels])
    lines = [f"{report.seekers} Seekers, {seconds / 60:.1f} minutes of play", "", by_source, "", by_level, "",
             f"Earned per hour of play, all levels: {_per_hour(earned, seconds)} shards (the starting purse is left out)"
             if seconds >= RATE_MIN_SEC else "Too little play for an hourly rate. That needs at least ten minutes."]
    lines += [f"{name}: {gained} from machines, {spent} spent on commissions" for name, (gained, spent) in sorted(report.parts.items())]
    lost = report.by_source.get(UNLOGGED)
    lines.append(f"WARNING: {lost.times} change(s) have no audit row." if lost else "Every shard in these saves is explained by an audit row.")
    return "\n".join(lines)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Shard income and spending by source and character level.")
    parser.add_argument("database", nargs="+", help="A Calyx profile database. Several are added together.")
    parser.add_argument("--json", action="store_true", help="Print the numbers as JSON instead of tables.")
    args = parser.parse_args(argv)
    report = Report()
    try:
        for path in args.database:
            read_database(path, report)
    except ProfileBackupError as error:
        print(f"Error: {error}", file=sys.stderr)
        return 1
    if args.json:
        print(json.dumps({
            "seekers": report.seekers,
            "by_source": {name: asdict(flow) for name, flow in report.by_source.items()},
            "parts": {name: {"gained": gained, "spent": spent} for name, (gained, spent) in report.parts.items()},
            "by_level": {level: {"seconds": round(report.seconds[level], 1), **asdict(report.by_level[level])}
                         for level in sorted({*report.by_level, *report.seconds})},
        }, indent=2))
    else:
        print(render(report))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
