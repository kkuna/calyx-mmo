"""Measure how long the Reach's machines last and how hard they hit, with scripted Seekers on one server.

Every Seeker carries starter gear at Seeker level 1, so the numbers are for a fight at the machine's own level
when the machine is level 1. Both sides grow at the same pace after that. Time runs faster than the clock."""
import argparse
import json
import re
import socket
import statistics
import time
from collections import defaultdict

from local_runtime import ROOT, LocalRuntime

WEAPONS = ("maul", "bow", "pulse", "spear")
# name: kind, tier, machines, players, seconds to aim for (for each machine in a pack)
FIGHTS = {
    "Sower alone": ("sower", "ordinary", 1, 1, (12, 18)),
    "Hound alone": ("hound", "ordinary", 1, 1, (20, 30)),
    "Fanear alone": ("fanear", "ordinary", 1, 1, (20, 30)),
    "Hound pack of three, each": ("hound", "ordinary", 3, 1, (12, 15)),
    "Fanear pack of three, each": ("fanear", "ordinary", 3, 1, (12, 15)),
    "Sower herd of three, each": ("sower", "ordinary", 3, 1, None),
    "Alpha alone": ("hound", "alpha", 1, 1, (90, 120)),
    "Alpha, four Seekers": ("hound", "alpha", 1, 4, (30, 40)),
    "Hound, four Seekers": ("hound", "ordinary", 1, 4, None),
}
ROW = re.compile(r"FIGHTCHECK FIGHT plan=(\S+) how=(\w+) secs=([\d.-]+) health=(\d+) exposed=([\d.]+) brittle=([\d.]+) "
                 r"taken=(\d+) blows=(\d+) biggest=(\d+) falls=(\d+) each=(\S+) bites=(\S+)")


def plan(repeats, only):
    out = []
    for name, (kind, tier, count, players, _) in FIGHTS.items():
        if only and not any(word.lower() in name.lower() for word in only):
            continue
        for weapon in WEAPONS:
            # Four Seekers bring one of each weapon's worth of fights, so they need fewer.
            for seed in range(1, (1 if players > 1 else repeats) + 1):
                out.append(f"{kind}:1:{tier}:{count}:{players}:{weapon}:fight:{seed}")
    if not only or "still" in only:
        out += [f"{kind}:1:ordinary:1:1:maul:still:{seed}" for kind in ("sower", "hound", "fanear") for seed in (1, 2)]
        out.append("hound:1:alpha:1:1:maul:still:1")
    return out


def run(repeats, only, fights=None):
    out = ROOT / "results" / time.strftime("fights-%Y%m%d-%H%M%S")
    fights = fights or plan(repeats, only)
    print("Report:", out, len(fights), "fights", flush=True)
    with LocalRuntime(out, quiet=True, drawn=0, plain=1) as rt:
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
            probe.bind(("127.0.0.1", rt.port))
        server = rt.start("server", ["/Game/Calyx/Clearing", "-server", f"-port={rt.port}", "-nullrhi", "-notracethreading",
                                     "-CalyxLocalGuests", "-CalyxFightCheck", "-CalyxFights=" + ",".join(fights),
                                     "-benchmark", "-fps=30"])
        rt.until(lambda: server.poll() is not None, 420, f"The fights did not finish in time, see {out}")
    text = (out / "server.log").read_text(encoding="utf-8", errors="replace")
    return out, text, fights


def report(text, fights):
    rows = [ROW.search(line) for line in text.splitlines() if "FIGHTCHECK FIGHT" in line]
    groups, still = defaultdict(list), []
    for m in rows:
        kind, level, tier, count, players, weapon, mode, seed = m[1].split(":")
        row = dict(weapon=weapon, seed=int(seed), how=m[2], secs=float(m[3]), health=int(m[4]), exposed=float(m[5]),
                   brittle=float(m[6]), taken=int(m[7]), blows=int(m[8]), biggest=int(m[9]), falls=int(m[10]),
                   each=[[float(x) for x in e.split("/")] for e in m[11].split(",")], bites=m[12], level=int(level))
        if mode == "still":
            still.append((kind, tier, row))
        else:
            groups[(kind, tier, int(count), int(players), mode)].append(row)
    summary = {}
    names = {v[:4]: (k, v[4]) for k, v in FIGHTS.items()}
    for (kind, tier, count, players, mode), its in groups.items():
        name, aim = names.get((kind, tier, count, players), (f"{kind} {tier} x{count}, {players} Seekers", None))
        won = [r for r in its if r["how"] == "won"]
        by = {w: statistics.median(r["secs"] / count for r in won if r["weapon"] == w) for w in WEAPONS if any(r["weapon"] == w for r in won)}
        if not by:
            print(f"{name}: no fight was won ({len(its)} tried)")
            continue
        mean = statistics.mean(by.values())
        broke = [e for r in won for e in r["each"] if e[1] >= 0]
        verdict = "" if not aim else " IN" if aim[0] <= mean <= aim[1] else " OUT"
        entry = dict(mode=mode, mean=round(mean, 1), aim=aim, byWeapon={k: round(v, 1) for k, v in by.items()}, health=won[0]["health"] // count,
                     won=len(won), fights=len(its), exposed=round(statistics.mean(r["exposed"] for r in won), 3),
                     exposedByWeapon={w: round(statistics.mean(r["exposed"] for r in won if r["weapon"] == w), 2) for w in by},
                     brittle=round(statistics.mean(r["brittle"] for r in won), 3),
                     partAt=round(statistics.mean(e[1] for e in broke), 1) if broke else None,
                     healthWhenPartBroke=round(statistics.mean(e[2] for e in broke), 2) if broke else None,
                     partBroke=f"{len(broke)}/{len(won) * count}", takenPerSeeker=round(statistics.mean(r["taken"] / players for r in won)),
                     refills=round(statistics.mean(r["falls"] / players for r in won), 2))
        summary[name if mode == "fight" else f"{name} ({mode})"] = entry
        print(f"{name:28}{' ' + mode if mode != 'fight' else ''} {mean:6.1f} s, aim {aim}{verdict}  health {entry['health']}  {entry['byWeapon']}  won {len(won)}/{len(its)}")
        print(f"{'':28} Exposed {entry['exposedByWeapon']}  Brittle {entry['brittle']}  part broke {entry['partBroke']} at {entry['partAt']} s with "
              f"{entry['healthWhenPartBroke']} health left, {entry['takenPerSeeker']} damage taken, {entry['refills']} refills")
    for kind, tier, row in still:
        print(f"Stood still against a {tier} {kind}: {row['how']} after {row['blows']} blows, {row['bites']}")
        summary[f"still {kind} {tier} {row['seed']}"] = row
    if len(rows) != len(fights):
        print(f"Only {len(rows)} of {len(fights)} fights reported.")
    return summary, len(rows) == len(fights)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repeats", type=int, default=3, help="Fights for each weapon and machine")
    parser.add_argument("--only", nargs="*", help="Words from the fight names, or still")
    parser.add_argument("--fights", nargs="*", help="Exact fights, as kind:level:tier:count:players:weapon:mode:seed")
    opts = parser.parse_args()
    out, text, fights = run(opts.repeats, opts.only, opts.fights)
    summary, complete = report(text, fights)
    (out / "fights.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
    bad = [line for line in text.splitlines() if any(k in line for k in ("Ensure condition failed", "LogCalyx: Error", "Fatal error:"))]
    print("\n".join(bad[:10]))
    if not complete or bad or "FIGHTCHECK DONE" not in text:
        raise SystemExit(f"The fights did not all finish. See {out}")
    print("Report:", out)
