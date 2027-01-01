"""Where experience comes from and how fast it arrives, read from a Calyx profile database.

    python scripts/experience_report.py <Reach.sqlite> [more.sqlite ...] [--json]

Every saved gain is written in the audit_log as gain:<source>:<level of the source>:<level of the Seeker>:<amount>.
The report adds those up by source and by the level the Seeker had, and checks them against the totals in the save.
Experience that no gain explains is listed as "Not in the log". Databases are opened read-only, and nobody is named.

An older save moves to the longer level table once. Everything before that was counted on another table and is left out.
Play time is counted as in shard_report.py.
"""
from __future__ import annotations

import argparse
from collections import defaultdict
from contextlib import closing
from dataclasses import dataclass, field
import json
from pathlib import Path
import re
import sys

from check_bull_save import LEVEL_XP_TABLE
from profile_backup import ProfileBackupError, _open_readonly, _validate_input_db_path
from shard_report import MACHINES, RATE_MIN_SEC, UNLOGGED, _per_hour, _seconds, _table, add_play_time, level_of

GAIN = re.compile(r"(?:^| )gain:([^: ]+):(\d+):(\d+):(\d+)(?= |$)")
TOTALS = re.compile(r"(?:^| )xp:(\d+):(\d+)(?= |$)")
RESCALE = "experience_rescale"
DEBUG = "Debug menu"
MADE = "Held when made"  # only Seekers written by a check
JOBS_FILE = Path(__file__).resolve().parents[1] / "Calyx/Config/Jobs.json"
KINDS = {"kill": "Machines", "job": "Jobs", "landmark": "Discoveries", "relay": "Discoveries", "gather": "Gathering"}  # the rest is Crafting
SINGLE = {
    "temper": "Temper", "retune": "Retune", "commission": "Nell's commissions",
    "gather.sunleaf": "Gathering: Sunleaf", "gather.scrap": "Gathering: scrap", "relay.ford": "Waking the Ford Relay",
}


@dataclass
class Flow:
    times: int = 0
    amount: int = 0

    def add(self, amount: int) -> None:
        self.times += 1
        self.amount += amount


@dataclass
class Report:
    seekers: int = 0
    by_source: dict[str, Flow] = field(default_factory=lambda: defaultdict(Flow))
    by_level: dict[int, Flow] = field(default_factory=lambda: defaultdict(Flow))
    by_kind: dict[str, int] = field(default_factory=lambda: defaultdict(int))
    other: dict[str, Flow] = field(default_factory=lambda: defaultdict(Flow))  # debug changes, and what nothing explains
    seconds: dict[int, float] = field(default_factory=lambda: defaultdict(float))


def job_titles() -> dict[str, str]:
    jobs = json.loads(JOBS_FILE.read_text(encoding="utf-8"))
    return {str(job["id"]): job["title"] for job in (jobs["jobs"] if isinstance(jobs, dict) else jobs)}


def source_name(source: str, jobs: dict[str, str]) -> str:
    kind, _, what = source.partition(".")
    if kind == "kill":
        return f"Machine: {MACHINES.get(what, what)}"
    if kind == "job":
        return f"Job: {jobs.get(what, what)}"
    if kind == "recipe":
        return f"Recipe {what}"
    if kind == "landmark":
        return f"Found: {what.replace('_', ' ')}"
    return SINGLE.get(source, source)


def read_database(path: str, report: Report) -> None:
    source = _validate_input_db_path(path, "database")
    with closing(_open_readonly(source, 5000)) as db:
        db.execute("BEGIN;")
        rows = db.execute("SELECT character_id, account_id, created_utc, action, xp, summary FROM audit_log ORDER BY id;").fetchall()
        totals = dict(db.execute("SELECT id, xp FROM characters;").fetchall())
        sessions = db.execute("SELECT account_id, issued_at, revoked_at FROM sessions ORDER BY issued_at;").fetchall()

    jobs = job_titles()
    last: dict[str, int] = {}
    changes: dict[str, list[tuple[float, int]]] = defaultdict(list)
    moved: dict[str, float] = {}
    upgraded = {row[0]: index for index, row in enumerate(rows) if row[3] == RESCALE}

    def unexplained(name: str, amount: int) -> None:
        if amount:
            report.other[name].add(amount)

    for index, (character, account, when, action, xp, summary) in enumerate(rows):
        first = upgraded.get(character, -1)
        if index < first:
            continue
        changes[account].append((_seconds(when), level_of(xp)))
        if index == first:
            moved[account] = max(moved.get(account, 0.0), _seconds(when))
            last[character] = xp
            continue
        found = TOTALS.search(summary)
        # A save that was copied or made by hand can start in the middle. What it held then was not earned here.
        before = last.get(character, 0 if action == "create" else int(found[1]) if found else xp)
        gained = 0
        for name, _, level, amount in GAIN.findall(summary):
            gained += int(amount)
            if name.startswith("debug_"):
                unexplained(DEBUG, int(amount))
                continue
            report.by_source[source_name(name, jobs)].add(int(amount))
            report.by_kind[KINDS.get(name.partition(".")[0], "Crafting")] += int(amount)
            report.by_level[int(level)].add(int(amount))
        unexplained(DEBUG if action.startswith("debug_") else MADE if action == "create" else UNLOGGED, xp - before - gained)
        last[character] = xp

    for character, xp in totals.items():
        report.seekers += 1
        unexplained(UNLOGGED, xp - last.get(character, xp))

    add_play_time(report.seconds, changes, [row for row in sessions if _seconds(row[1]) >= moved.get(row[0], 0.0)])


def render(report: Report) -> str:
    seconds = sum(report.seconds.values())
    total = sum(flow.amount for flow in report.by_source.values())
    times = sum(flow.times for flow in report.by_source.values())

    def share(amount: int) -> str:
        return f"{amount * 100 / total:.0f}%" if total else "-"

    ordered = sorted(report.by_source.items(), key=lambda it: (-it[1].amount, it[0]))
    by_source = _table(("Source", "Times", "Experience", "Each", "Share"), [
        (name, flow.times, flow.amount, round(flow.amount / flow.times), share(flow.amount)) for name, flow in ordered
    ] + [("Total", times, total, "", "")])

    def level_row(level: int) -> tuple:
        amount, spent = report.by_level[level].amount, report.seconds[level]
        step = LEVEL_XP_TABLE[level] - LEVEL_XP_TABLE[level - 1] if level < len(LEVEL_XP_TABLE) else 0
        pace = f"{step * spent / amount / 60:,.0f}" if amount and step and spent >= RATE_MIN_SEC else "-"
        return str(level), f"{spent / 60:.1f}", report.by_level[level].times, amount, _per_hour(amount, spent), step, pace

    levels = sorted(set(report.by_level) | {level for level, spent in report.seconds.items() if spent >= 1})
    by_level = _table(("Level", "Minutes", "Gains", "Experience", "Per hour", "Level takes", "Minutes at this pace"),
                      [level_row(level) for level in levels])
    lines = [f"{report.seekers} Seekers, {seconds / 60:.1f} minutes of play", "", by_source, "", by_level, ""]
    if total:
        lines.append("By kind: " + ", ".join(f"{name} {share(amount)}" for name, amount in sorted(report.by_kind.items(), key=lambda it: -it[1])))
    lines.append(f"Experience per hour of play, all levels: {_per_hour(total, seconds)}" if seconds >= RATE_MIN_SEC
                 else "Too little play for an hourly rate. That needs at least ten minutes.")
    if DEBUG in report.other:
        flow = report.other[DEBUG]
        lines.append(f"The debug menu changed experience {flow.times} time(s), {flow.amount:+,} in all. That is not in the tables.")
    if MADE in report.other:
        flow = report.other[MADE]
        lines.append(f"{flow.times} test Seeker(s) already held {flow.amount:,} when they were made. That is not in the tables.")
    lost = report.other.get(UNLOGGED)
    lines.append(f"WARNING: {lost.times} change(s) have no gain in the log, {lost.amount:+,} experience in all." if lost
                 else "All experience in these saves is explained by the log.")
    return "\n".join(lines)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Experience by source and character level, and per hour of play.")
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
            "by_source": {name: vars(flow) for name, flow in report.by_source.items()},
            "by_kind": dict(report.by_kind),
            "by_level": {level: {"seconds": round(report.seconds[level], 1), **vars(report.by_level[level])}
                         for level in sorted({*report.by_level, *report.seconds})},
            "other": {name: vars(flow) for name, flow in report.other.items()},
        }, indent=2))
    else:
        print(render(report))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
