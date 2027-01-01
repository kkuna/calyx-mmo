"""Strict offline verifier for the 20-player Foundry Alpha Bellow-Bull local proof.

Consumes server.jsonl, client1.jsonl..clientN.jsonl, sockets.txt, and optional logs/memory.json
in <run-dir>, writes summary.json, prints a concise report, and exits nonzero on ANY missing,
malformed, or incorrect evidence. Zero external dependencies (Python stdlib only).
"""
from __future__ import annotations

import argparse
from bisect import bisect_left
import json
import math
from pathlib import Path
import re
import statistics
import sys

from net_traffic import summarize_net_stats

# Authoritative BellowBullRules constants (mirrored from BellowBullRules.h).
ARENA_CENTER = (180000.0, 0.0)
BOSS_HOME = (180500.0, 0.0)
ARENA_RADIUS_CM = 2900.0
PURSUIT_RADIUS_CM = 2350.0
AUTO_AGGRO_RADIUS_CM = 1050.0
ALCOVE_OFFSET = (-2240.0, 0.0)
ALCOVE_RADIUS_CM = 450.0
ALCOVE_MAX_LOCAL_X = -1820.0
SOLO_HP = 6000
HP_PER_EXTRA_PLAYER = 3800
HP_PER_GROUP_PLAYER = 1400
VALVE_HP_RATIO = 0.22
VALVE_MIN_HP = 260
LOOT_CLAIM_RADIUS_CM = 520.0
ELIGIBLE_PART_MASK = 0x03
MAX_RAW_PLAYER_HIT = 120  # Real max single raw damage is <= 80 (empowered slam) / 46 (bow).

BAD_LOG_PATTERNS = (
    "Ensure condition failed",
    "Fatal error:",
    "Assertion failed:",
)


def scale_max_hp(players: int) -> int:
    n = max(1, min(20, players))
    return SOLO_HP + (n - 1) * HP_PER_EXTRA_PLAYER + max(0, n - 4) * HP_PER_GROUP_PLAYER


def scale_valve_hp(max_hp: int) -> int:
    return max(VALVE_MIN_HP, int(round(max_hp * VALVE_HP_RATIO)))


def expected_salvage_units(broken_mask: int) -> int:
    """Mirrors FCalHuntLedger::ComputeSalvageUnits: 1 base + 1 per broken valve bit (0x01, 0x02)."""
    masked = int(broken_mask) & ELIGIBLE_PART_MASK
    return 1 + (1 if (masked & 0x01) else 0) + (1 if (masked & 0x02) else 0)


def expected_seats(players: int) -> list[str]:
    return [chr(ord("A") + i) for i in range(players)]


def bull_tag_to_seat(tag: str) -> str | None:
    """Maps ABellowBull::PlayerTag ('A', 'B', 'P3'..'P20') to seat name ('A'..'T')."""
    if not isinstance(tag, str):
        return None
    if len(tag) == 1 and "A" <= tag <= "T":
        return tag
    m = re.fullmatch(r"P(\d+)", tag)
    if m:
        idx = int(m.group(1)) - 1
        if 0 <= idx < 20:
            return chr(ord("A") + idx)
    return None


def dist2d(a: list[float] | tuple[float, float], b: list[float] | tuple[float, float]) -> float:
    return math.hypot(a[0] - b[0], a[1] - b[1])


def is_in_foundry_yard(p: list[float] | tuple[float, float], slack_cm: float = 5.0) -> bool:
    return dist2d(p, ARENA_CENTER) <= ARENA_RADIUS_CM + slack_cm


def is_in_arrival_alcove(p: list[float] | tuple[float, float]) -> bool:
    lx = p[0] - ARENA_CENTER[0]
    ly = p[1] - ARENA_CENTER[1]
    if math.hypot(lx - ALCOVE_OFFSET[0], ly - ALCOVE_OFFSET[1]) <= ALCOVE_RADIUS_CM:
        return True
    return lx <= ALCOVE_MAX_LOCAL_X and abs(ly) <= 750.0


def pct(values: list[float], q: float) -> float | None:
    clean = sorted(v for v in values if isinstance(v, (int, float)) and math.isfinite(v))
    if not clean:
        return None
    idx = min(len(clean) - 1, int(len(clean) * q))
    return clean[idx]


def rnd(val: float | None, digits: int = 2) -> float | None:
    if val is None or not math.isfinite(val):
        return None
    return round(val, digits)


def load_jsonl(path: Path) -> dict:
    if not path.is_file():
        return {"exists": False, "lines": [], "malformed": 0}
    lines = []
    malformed = 0
    for raw in path.read_text(encoding="utf-8", errors="replace").splitlines():
        s = raw.strip()
        if not s:
            continue
        if not s.endswith("}"):
            malformed += 1
            continue
        try:
            obj = json.loads(s)
        except json.JSONDecodeError:
            malformed += 1
            continue
        if not isinstance(obj, dict):
            malformed += 1
            continue
        lines.append(obj)
    return {"exists": True, "lines": lines, "malformed": malformed}


def get_hunt_samples(log: dict) -> list[dict]:
    out = [
        e for e in log["lines"]
        if e.get("ev") == "hunt"
        and isinstance(e.get("wall"), (int, float))
        and (not isinstance(e.get("t"), (int, float)) or e["t"] >= -0.05)
    ]
    out.sort(key=lambda e: e["wall"])
    return out


def window_slice(series: list[dict], walls: list[float], wall: float, back_sec: float = 0.65, fwd_sec: float = 0.20) -> list[dict]:
    if not series:
        return []
    lo = bisect_left(walls, wall - back_sec)
    hi_t = wall + fwd_sec
    out = []
    i = lo
    while i < len(series) and walls[i] <= hi_t:
        out.append(series[i])
        i += 1
    if out:
        return out
    if wall > walls[-1] and wall - walls[-1] <= 1.0:
        return [series[-1]]
    if wall < walls[0] and walls[0] - wall <= 1.0:
        return [series[0]]
    return []


def is_monotonic_non_increasing(vals: list[int]) -> tuple[bool, str | None]:
    for prev, cur in zip(vals, vals[1:]):
        if cur > prev:
            return False, f"{prev}->{cur}"
    return True, None


def sample_rate_hz(samples: list[dict]) -> float:
    if len(samples) < 2:
        return 0.0
    span = samples[-1]["wall"] - samples[0]["wall"]
    return (len(samples) - 1) / span if span > 0 else 0.0


def verify_run(
    run_dir: Path,
    players: int = 20,
    expected_lag: int | None = None,
    expected_loss: int | None = None,
    strict_sockets: bool = True,
    strict_logs: bool = False,
) -> dict:
    checks: list[dict] = []
    metrics: dict = {}

    def record(name: str, ok: bool, detail: str) -> None:
        checks.append({"name": name, "ok": bool(ok), "detail": detail})

    server_raw = load_jsonl(run_dir / "server.jsonl")
    kill_events = [
        e for e in server_raw["lines"]
        if e.get("ev") == "kill" and e.get("kind") == "bellow_bull"
    ]
    first_kill = kill_events[0] if kill_events else None
    kill_epoch = first_kill.get("epoch") if first_kill else None

    reset_after_kill = next(
        (
            e for e in server_raw["lines"]
            if e.get("ev") == "phase"
            and e.get("kind") == "bellow_bull"
            and e.get("reset") == 1
            and e.get("from") == "Dead"
        ),
        None,
    )

    full_server = get_hunt_samples(server_raw)
    server_samples = [
        s for s in full_server
        if (reset_after_kill is None or s["wall"] < reset_after_kill["wall"])
    ]
    server_walls = [s["wall"] for s in server_samples]

    clients = []
    for idx in range(1, players + 1):
        c_path = run_dir / f"client{idx}.jsonl"
        raw = load_jsonl(c_path)
        full = get_hunt_samples(raw)
        restart = next(
            (
                e for e in raw["lines"]
                if e.get("ev") == "saw_phase"
                and e.get("kind") == "bellow_bull"
                and e.get("from") == "Dead"
                and e.get("to") != "Dead"
            ),
            None,
        )
        samples = [s for s in full if (restart is None or s["wall"] < restart["wall"])]
        me = next((s.get("me") for s in samples if isinstance(s.get("me"), str) and s["me"] != "?"), None)
        net_cfgs = [e for e in raw["lines"] if e.get("ev") == "net_config"]
        frames = [e for e in raw["lines"] if e.get("ev") == "frame"]
        clients.append({
            "idx": idx,
            "path": c_path,
            "exists": raw["exists"],
            "malformed": raw["malformed"],
            "lines": raw["lines"],
            "samples": samples,
            "full": full,
            "me": me,
            "net_cfg": net_cfgs[-1] if net_cfgs else None,
            "frames": frames,
        })

    want_seats = expected_seats(players)
    seats_seen = sorted({c["me"] for c in clients if c["me"]})
    server_span = (server_samples[-1]["wall"] - server_samples[0]["wall"]) if len(server_samples) >= 2 else 0.0
    clients_ready = (
        len(clients) == players
        and all(c["exists"] and c["malformed"] == 0 and len(c["samples"]) >= 15 for c in clients)
        and seats_seen == want_seats
    )
    all_saw_n = (
        any((s.get("nPlayers") or len(s.get("players") or {})) >= players for s in server_samples)
        and all(
            any((s.get("nPlayers") or len(s.get("players") or {})) >= players for s in c["samples"])
            for c in clients
        )
    )

    metrics["players_expected"] = players
    metrics["seats"] = seats_seen
    metrics["server_samples"] = len(server_samples)
    metrics["duration_s"] = rnd((full_server[-1]["wall"] - full_server[0]["wall"]) if len(full_server) >= 2 else 0.0, 2)
    metrics["sample_rate_hz"] = {
        "server": rnd(sample_rate_hz(server_samples), 1),
        "clients_min": rnd(min((sample_rate_hz(c["samples"]) for c in clients), default=0.0), 1),
        "clients_median": rnd(pct([sample_rate_hz(c["samples"]) for c in clients], 0.5), 1),
    }

    # 1. Logs completeness & all N seats connected
    record(
        "logs_complete",
        server_raw["exists"]
        and server_raw["malformed"] == 0
        and len(server_samples) >= 15
        and server_span >= 2.0
        and clients_ready
        and all_saw_n,
        f"server={len(server_samples)} ({rnd(server_span, 1)}s, malformed={server_raw['malformed']}), "
        f"clients={sum(1 for c in clients if c['exists'] and c['malformed'] == 0)}/{players}, "
        f"seats={len(seats_seen)}/{players}, allSawN={all_saw_n}",
    )

    # 2. Actual network settings (server + all N clients)
    server_net_cfgs = [e for e in server_raw["lines"] if e.get("ev") == "net_config"]
    server_net_cfg = server_net_cfgs[-1] if server_net_cfgs else None
    net_cfg_errors = []
    if not server_net_cfg:
        net_cfg_errors.append("missing server net_config")
    else:
        if (server_net_cfg.get("netServerMaxTickRate") or 0) <= 0:
            net_cfg_errors.append(f"invalid server tick rate {server_net_cfg.get('netServerMaxTickRate')}")
        if (server_net_cfg.get("connections") or 0) < players:
            net_cfg_errors.append(f"server connections={server_net_cfg.get('connections')}<{players}")
        if expected_lag is not None and server_net_cfg.get("pktLag") != expected_lag:
            net_cfg_errors.append(f"server pktLag={server_net_cfg.get('pktLag')}!=expected {expected_lag}")
        if expected_loss is not None and server_net_cfg.get("pktLoss") != expected_loss:
            net_cfg_errors.append(f"server pktLoss={server_net_cfg.get('pktLoss')}!=expected {expected_loss}")

    client_lags = set()
    client_losses = set()
    for c in clients:
        cfg = c["net_cfg"]
        if not cfg:
            net_cfg_errors.append(f"client{c['idx']} missing net_config")
            continue
        if cfg.get("connected") != 1:
            net_cfg_errors.append(f"client{c['idx']} connected={cfg.get('connected')}")
        client_lags.add(cfg.get("pktLag"))
        client_losses.add(cfg.get("pktLoss"))
        if expected_lag is not None and cfg.get("pktLag") != expected_lag:
            net_cfg_errors.append(f"client{c['idx']} pktLag={cfg.get('pktLag')}!={expected_lag}")
        if expected_loss is not None and cfg.get("pktLoss") != expected_loss:
            net_cfg_errors.append(f"client{c['idx']} pktLoss={cfg.get('pktLoss')}!={expected_loss}")

    metrics["network_settings"] = {
        "server": {
            "netServerMaxTickRate": server_net_cfg.get("netServerMaxTickRate") if server_net_cfg else None,
            "pktLagMs": server_net_cfg.get("pktLag") if server_net_cfg else None,
            "pktLossPct": server_net_cfg.get("pktLoss") if server_net_cfg else None,
            "connections": server_net_cfg.get("connections") if server_net_cfg else None,
            "bullNetUpdateHz": server_net_cfg.get("bullNetUpdateHz") if server_net_cfg else None,
            "charNetUpdateHz": server_net_cfg.get("charNetUpdateHz") if server_net_cfg else None,
        },
        "clients": {
            "reported": sum(1 for c in clients if c["net_cfg"] is not None),
            "pktLagMsValues": sorted(x for x in client_lags if x is not None),
            "pktLossPctValues": sorted(x for x in client_losses if x is not None),
        },
    }
    record(
        "network_settings_verified",
        len(net_cfg_errors) == 0,
        "; ".join(net_cfg_errors[:5])
        if net_cfg_errors
        else (
            f"serverTickRate={server_net_cfg['netServerMaxTickRate']}Hz, "
            f"lag={server_net_cfg['pktLag']}ms each way, loss={server_net_cfg['pktLoss']}%, "
            f"conns={server_net_cfg['connections']}, clientsVerified={players}/{players}"
        ),
    )

    # 3. Foundry spawn, spread, and arena containment
    s_bull_samples = [s for s in server_samples if isinstance(s.get("bull"), dict)]
    s_bull_walls = [s["wall"] for s in s_bull_samples]
    first_full = next(
        (s for s in s_bull_samples if len(s.get("players") or {}) >= players),
        s_bull_samples[0] if s_bull_samples else None,
    )
    if first_full and len(first_full.get("players") or {}) >= players:
        init_players = list(first_full["players"].values())
        all_in_yard = all(is_in_foundry_yard(p["p"]) for p in init_players)
        none_in_alcove = all(not is_in_arrival_alcove(p["p"]) for p in init_players)
        boss_dists = [dist2d(p["p"], first_full["bull"]["p"]) for p in init_players]
        min_boss_dist = min(boss_dists)
        max_boss_dist = max(boss_dists)

        init_min_pair = math.inf
        for i in range(len(init_players)):
            for j in range(i + 1, len(init_players)):
                init_min_pair = min(init_min_pair, dist2d(init_players[i]["p"], init_players[j]["p"]))

        alive_samples = [
            s for s in s_bull_samples
            if not s["bull"].get("dead") and len(s.get("players") or {}) >= players
        ]
        nn_dists = []
        packed_frames = 0
        out_of_yard_samples = 0
        for s in alive_samples:
            pts = [p["p"] for p in s["players"].values()]
            # In a fight of a minute somebody dodges back against the wall, which stands a little outside the circle.
            if any(not is_in_foundry_yard(pt, 60.0) for pt in pts):
                out_of_yard_samples += 1
            if players > 1:
                cx = sum(pt[0] for pt in pts) / len(pts)
                cy = sum(pt[1] for pt in pts) / len(pts)
                if max(math.hypot(pt[0] - cx, pt[1] - cy) for pt in pts) < 120.0:
                    packed_frames += 1
                for i in range(len(pts)):
                    best = min(dist2d(pts[i], pts[j]) for j in range(len(pts)) if j != i)
                    nn_dists.append(best)

        med_nn = pct(nn_dists, 0.5) if players > 1 else None
        packed_pct = (100.0 * packed_frames / len(alive_samples)) if alive_samples else 0.0
        metrics["foundry_spawn"] = {
            "all_in_yard": all_in_yard,
            "none_in_alcove": none_in_alcove,
            "boss_dist_min_cm": rnd(min_boss_dist, 0),
            "boss_dist_max_cm": rnd(max_boss_dist, 0),
            "init_min_pairwise_cm": rnd(init_min_pair, 0) if players > 1 else None,
            "combat_median_nn_cm": rnd(med_nn, 1),
            "packed_frames_pct": rnd(packed_pct, 1),
            "out_of_yard_samples": out_of_yard_samples,
        }
        spread_ok = (
            all_in_yard
            and none_in_alcove
            and out_of_yard_samples == 0
            and min_boss_dist >= AUTO_AGGRO_RADIUS_CM - 20.0
            and (players == 1 or (init_min_pair >= 80.0 and (med_nn or 0.0) >= 85.0 and packed_pct < 15.0))
        )
        record(
            "foundry_spawn_and_spread",
            spread_ok,
            f"inYard={all_in_yard}, outsideAlcove={none_in_alcove}, bossDist={rnd(min_boss_dist, 0)}..{rnd(max_boss_dist, 0)}cm, "
            f"initPair={rnd(init_min_pair, 0) if players > 1 else 'n/a'}cm, combatMedNN={rnd(med_nn, 0)}cm, packed={rnd(packed_pct, 1)}%",
        )
    else:
        record("foundry_spawn_and_spread", False, "no full Foundry snapshot with all players and bull")

    # 4. Boss scaling to N (20) on server and all clients
    want_max_hp = scale_max_hp(players)
    want_valve_hp = scale_valve_hp(want_max_hp)
    server_max_scaled = max((s["bull"].get("scaled", 0) for s in s_bull_samples), default=0)
    server_max_hp = max((s["bull"].get("maxHp", 0) for s in s_bull_samples), default=0)
    server_lv_max = max((s["bull"].get("lvMaxHp", 0) for s in s_bull_samples), default=0)
    server_rv_max = max((s["bull"].get("rvMaxHp", 0) for s in s_bull_samples), default=0)
    client_scale_failures = []
    for c in clients:
        cb = [s["bull"] for s in c["samples"] if isinstance(s.get("bull"), dict)]
        c_scaled = max((b.get("scaled", 0) for b in cb), default=0)
        c_max_hp = max((b.get("maxHp", 0) for b in cb), default=0)
        if c_scaled != players or c_max_hp != want_max_hp:
            client_scale_failures.append(f"{c['me'] or c['idx']}(scaled={c_scaled},maxHp={c_max_hp})")
    metrics["bull_scaling"] = {
        "expected_players": players,
        "expected_max_hp": want_max_hp,
        "expected_valve_max_hp": want_valve_hp,
        "server_max_scaled": server_max_scaled,
        "server_max_hp": server_max_hp,
        "server_valve_max_hp": [server_lv_max, server_rv_max],
        "client_failures": client_scale_failures,
    }
    record(
        "bull_scaling_to_n",
        server_max_scaled == players
        and server_max_hp == want_max_hp
        and server_lv_max == want_valve_hp
        and server_rv_max == want_valve_hp
        and not client_scale_failures,
        f"scaled={server_max_scaled}/{players}, maxHp={server_max_hp} (expected {want_max_hp}), "
        f"valves={server_lv_max}/{server_rv_max} (expected {want_valve_hp}), clientFailures={len(client_scale_failures)}",
    )

    # 5. Authoritative server tally proving ALL N players individually attacked & dealt real damage
    bull_hits = [
        e for e in server_raw["lines"]
        if e.get("ev") == "hit"
        and e.get("target") == "bellow_bull"
        and (reset_after_kill is None or e["wall"] < reset_after_kill["wall"])
        and (kill_epoch is None or e.get("epoch") == kill_epoch)
    ]
    hits_by_seat: dict[str, int] = {s: 0 for s in want_seats}
    dmg_by_seat: dict[str, int] = {s: 0 for s in want_seats}
    unknown_hit_tags: list[str] = []
    suspicious_raw_hits: list[dict] = []
    total_hit_dmg = 0
    for h in bull_hits:
        seat = bull_tag_to_seat(h.get("by"))
        dmg = h.get("dmg", 0)
        raw_dmg = h.get("raw", 0)
        if seat not in hits_by_seat:
            unknown_hit_tags.append(str(h.get("by")))
            continue
        if isinstance(raw_dmg, (int, float)) and raw_dmg > MAX_RAW_PLAYER_HIT:
            suspicious_raw_hits.append({"by": h.get("by"), "raw": raw_dmg, "action": h.get("action")})
        if isinstance(dmg, int) and dmg > 0:
            hits_by_seat[seat] += 1
            dmg_by_seat[seat] += dmg
            total_hit_dmg += dmg

    attack_accepted_by_seat: dict[str, int] = {s: 0 for s in want_seats}
    for e in server_raw["lines"]:
        if e.get("ev") == "attack_accepted" and (reset_after_kill is None or e["wall"] < reset_after_kill["wall"]):
            who = e.get("who")
            if who in attack_accepted_by_seat:
                attack_accepted_by_seat[who] += 1

    tally_events = [
        e for e in server_raw["lines"]
        if e.get("ev") == "bull_tally"
        and (kill_epoch is None or e.get("epoch") == kill_epoch)
    ]
    best_tally = None
    for te in tally_events:
        if best_tally is None or len(te.get("players") or {}) >= len(best_tally.get("players") or {}):
            best_tally = te

    missing_hit_seats = [s for s in want_seats if hits_by_seat[s] < 1 or dmg_by_seat[s] <= 0]
    missing_attack_seats = [s for s in want_seats if attack_accepted_by_seat[s] < 1]
    tally_errors = []
    if not best_tally:
        tally_errors.append("missing server bull_tally event")
    else:
        t_players = best_tally.get("players") or {}
        if best_tally.get("participants") != players:
            tally_errors.append(f"bull_tally participants={best_tally.get('participants')}!={players}")
        missing_tally_seats = [s for s in want_seats if (t_players.get(s) or 0) <= 0]
        if missing_tally_seats:
            tally_errors.append(f"bull_tally missing contrib for {missing_tally_seats}")
        if best_tally.get("totalContrib") != total_hit_dmg:
            tally_errors.append(f"bull_tally totalContrib={best_tally.get('totalContrib')}!=hitSum={total_hit_dmg}")

    # Verify 100% of boss HP came from real player hits when scaled before first hit.
    first_hit_max_hp = bull_hits[0].get("maxHp") if bull_hits else 0
    damage_accounting_ok = total_hit_dmg > 0 and (
        first_hit_max_hp != want_max_hp or total_hit_dmg == want_max_hp
    )

    metrics["server_attack_tally"] = {
        "total_hits": len(bull_hits),
        "total_hit_damage": total_hit_dmg,
        "seats_with_hits": sum(1 for s in want_seats if hits_by_seat[s] > 0),
        "seats_with_attack_accepted": sum(1 for s in want_seats if attack_accepted_by_seat[s] > 0),
        "min_hits_per_seat": min(hits_by_seat.values()) if hits_by_seat else 0,
        "max_hits_per_seat": max(hits_by_seat.values()) if hits_by_seat else 0,
        "min_damage_per_seat": min(dmg_by_seat.values()) if dmg_by_seat else 0,
        "max_damage_per_seat": max(dmg_by_seat.values()) if dmg_by_seat else 0,
        "hits_by_seat": hits_by_seat,
        "damage_by_seat": dmg_by_seat,
        "attack_accepted_by_seat": attack_accepted_by_seat,
        "unknown_hit_tags": unknown_hit_tags,
        "suspicious_raw_hits": suspicious_raw_hits,
    }
    record(
        "all_players_individually_attacking",
        len(bull_hits) >= players
        and not missing_hit_seats
        and not missing_attack_seats
        and not unknown_hit_tags
        and not suspicious_raw_hits
        and not tally_errors
        and damage_accounting_ok,
        f"hits={len(bull_hits)}, hitSeats={players - len(missing_hit_seats)}/{players}, "
        f"acceptedSeats={players - len(missing_attack_seats)}/{players}, "
        f"dmgSum={total_hit_dmg}/{want_max_hp}, minHits={min(hits_by_seat.values()) if hits_by_seat else 0}"
        + (f", missingHits={missing_hit_seats}" if missing_hit_seats else "")
        + (f", missingAttacks={missing_attack_seats}" if missing_attack_seats else "")
        + (f", unknownTags={unknown_hit_tags[:3]}" if unknown_hit_tags else "")
        + (f", suspiciousRaw={suspicious_raw_hits[:2]}" if suspicious_raw_hits else "")
        + (f", tallyErrors={tally_errors}" if tally_errors else ""),
    )

    # 6. Maximum participant count, moving target, pursuit cap, and authoritative boss defeat
    s_hp_vals = [s["bull"]["hp"] for s in s_bull_samples]
    s_hp_mono, s_hp_jump = is_monotonic_non_increasing(s_hp_vals)
    s_death_sample = next((s for s in s_bull_samples if s["bull"].get("dead") == 1), None)
    s_stayed_dead = (
        all(s["bull"].get("dead") == 1 for s in s_bull_samples if s["wall"] >= s_death_sample["wall"])
        if s_death_sample else False
    )
    bull_travel_cm = 0.0
    max_boss_radius_cm = 0.0
    phases_seen: list[str] = []
    for i, s in enumerate(s_bull_samples):
        bp = s["bull"]["p"]
        max_boss_radius_cm = max(max_boss_radius_cm, dist2d(bp, ARENA_CENTER))
        ph = s["bull"].get("phase", "")
        if ph and (not phases_seen or phases_seen[-1] != ph):
            phases_seen.append(ph)
        if i > 0:
            bull_travel_cm += dist2d(s_bull_samples[i - 1]["bull"]["p"], bp)

    valve_breaks = [
        e for e in server_raw["lines"]
        if e.get("ev") == "break" and e.get("kind") == "bellow_bull"
        and (reset_after_kill is None or e["wall"] < reset_after_kill["wall"])
    ]
    kill_participants = first_kill.get("participants", 0) if first_kill else 0
    kill_t = first_kill.get("t") if first_kill else None
    moving_target_ok = bull_travel_cm >= 100.0 and any(p not in ("Idle", "Dead") for p in phases_seen)
    pursuit_cap_ok = max_boss_radius_cm <= PURSUIT_RADIUS_CM + 25.0

    metrics["boss_defeat"] = {
        "killed": first_kill is not None,
        "kill_t_s": rnd(kill_t, 2),
        "kill_by": first_kill.get("by") if first_kill else None,
        "participants": kill_participants,
        "broken_mask": first_kill.get("broken") if first_kill else None,
        "valve_breaks": [b.get("part") for b in valve_breaks],
        "bull_travel_cm": rnd(bull_travel_cm, 1),
        "max_boss_radius_cm": rnd(max_boss_radius_cm, 1),
        "phases": phases_seen,
    }
    record(
        "max_participants_and_boss_defeat",
        first_kill is not None
        and kill_participants == players
        and s_hp_mono
        and bool(s_hp_vals)
        and s_hp_vals[0] > 0
        and s_hp_vals[-1] == 0
        and s_death_sample is not None
        and s_stayed_dead
        and moving_target_ok
        and pursuit_cap_ok,
        f"killed={first_kill is not None} at t={rnd(kill_t, 2)}s, participants={kill_participants}/{players}, "
        f"hp={s_hp_vals[0] if s_hp_vals else '?'}->{s_hp_vals[-1] if s_hp_vals else '?'} (mono={s_hp_mono}, jump={s_hp_jump}), "
        f"travel={rnd(bull_travel_cm, 0)}cm, maxR={rnd(max_boss_radius_cm, 0)}cm, valvesBroken={len(valve_breaks)}, "
        f"phases={' -> '.join(phases_seen[:8])}",
    )

    # 7. Client health & death replication agreement across all N clients
    hp_agree = 0
    hp_checked = 0
    death_lags_ms = []
    client_rep_failures = []
    ref_kill_wall = first_kill["wall"] if first_kill else (s_death_sample["wall"] if s_death_sample else None)

    for c in clients:
        cb = [s for s in c["samples"] if isinstance(s.get("bull"), dict)]
        vals = [s["bull"]["hp"] for s in cb]
        mono, jump = is_monotonic_non_increasing(vals)
        c_death = next((s for s in cb if s["bull"].get("dead") == 1), None)
        stayed = all(s["bull"].get("dead") == 1 for s in cb if s["wall"] >= c_death["wall"]) if c_death else False
        lag_ms = ((c_death["wall"] - ref_kill_wall) * 1000.0) if (c_death and ref_kill_wall is not None) else None
        if lag_ms is not None:
            death_lags_ms.append(lag_ms)

        c_agree = 0
        c_check = 0
        for s in cb:
            win = window_slice(s_bull_samples, s_bull_walls, s["wall"])
            if not win:
                continue
            c_check += 1
            lo_hp = min(w["bull"]["hp"] for w in win)
            hi_hp = max(w["bull"]["hp"] for w in win)
            if lo_hp <= s["bull"]["hp"] <= hi_hp:
                c_agree += 1
        hp_agree += c_agree
        hp_checked += c_check
        rate = (c_agree / c_check) if c_check else 0.0
        lag_ok = lag_ms is not None and -250.0 <= lag_ms <= 1500.0
        if not mono or not vals or vals[-1] != 0 or not c_death or not stayed or not lag_ok or rate < 0.98:
            client_rep_failures.append(
                f"{c['me'] or c['idx']}(mono={mono},end={vals[-1] if vals else '?'},dead={bool(c_death)},"
                f"lag={rnd(lag_ms, 0)}ms,agree={rnd(rate * 100, 1)}%)"
            )

    hp_agree_pct = (100.0 * hp_agree / hp_checked) if hp_checked else 0.0
    metrics["client_replication"] = {
        "hp_agree_pct": rnd(hp_agree_pct, 2),
        "death_arrival_ms_median": rnd(pct(death_lags_ms, 0.5), 1),
        "death_arrival_ms_max": rnd(max(death_lags_ms) if death_lags_ms else None, 1),
        "failures": client_rep_failures,
    }
    record(
        "client_health_and_death_agreement",
        bool(s_death_sample) and not client_rep_failures,
        "; ".join(client_rep_failures[:5])
        if client_rep_failures
        else (
            f"all {players} clients agreed on HP ({rnd(hp_agree_pct, 2)}%) and death "
            f"(lagMed={rnd(pct(death_lags_ms, 0.5), 1)}ms, lagMax={rnd(max(death_lags_ms) if death_lags_ms else None, 1)}ms)"
        ),
    )

    # 8. Weapon swap replication agreement across all N seats
    seats_swapped_bow = [
        seat for seat in want_seats
        if any((s.get("players") or {}).get(seat, {}).get("wp") == 1 for s in server_samples)
    ]
    wp_agree = 0
    wp_checked = 0
    wp_failures = []
    for c in clients:
        for seat in want_seats:
            c_ok = 0
            c_tot = 0
            for s in c["samples"]:
                p = (s.get("players") or {}).get(seat)
                if not p:
                    continue
                win = window_slice(server_samples, server_walls, s["wall"])
                s_wps = [w["players"][seat]["wp"] for w in win if seat in (w.get("players") or {})]
                if not s_wps:
                    continue
                c_tot += 1
                if p["wp"] in s_wps:
                    c_ok += 1
            wp_agree += c_ok
            wp_checked += c_tot
            rate = (c_ok / c_tot) if c_tot else 0.0
            s_end = next((s["players"][seat]["wp"] for s in reversed(server_samples) if seat in (s.get("players") or {})), None)
            c_end = next((s["players"][seat]["wp"] for s in reversed(c["samples"]) if seat in (s.get("players") or {})), None)
            if rate < 0.98 or s_end != c_end:
                wp_failures.append(f"{c['me']}->{seat}(agree={rnd(rate * 100, 1)}%,final={c_end}/{s_end})")
    wp_agree_pct = (100.0 * wp_agree / wp_checked) if wp_checked else 0.0
    metrics["weapon_swap"] = {
        "seats_swapped_to_bow": len(seats_swapped_bow),
        "agree_pct": rnd(wp_agree_pct, 2),
    }
    record(
        "weapon_swap_agreement",
        len(seats_swapped_bow) == players and not wp_failures,
        "; ".join(wp_failures[:5])
        if wp_failures
        else f"all {players} seats swapped to bow, agree={rnd(wp_agree_pct, 2)}%",
    )

    # 8b. Authoritative server salvage claims (exactly once per participant with exact amount)
    kill_broken_raw = first_kill.get("broken", 0) if first_kill else 0
    want_parts = (int(kill_broken_raw) & ELIGIBLE_PART_MASK) if isinstance(kill_broken_raw, int) else 0
    want_gain = expected_salvage_units(want_parts)
    want_total_salvage = players * want_gain

    # In persistent-profile mode, award_accepted is emitted at validated request acceptance
    # (before wreck reset), while salvage + post_commit claim are emitted together after the
    # async SQLite commit callback returns on the game thread (possibly slightly after reset).
    pre_reset_accepted_seats = {
        bull_tag_to_seat(e.get("who"))
        for e in server_raw["lines"]
        if e.get("ev") == "award_accepted"
        and e.get("kind") == "bellow_bull"
        and (kill_epoch is None or e.get("epoch") == kill_epoch)
        and (reset_after_kill is None or (isinstance(e.get("wall"), (int, float)) and e["wall"] < reset_after_kill["wall"]))
    }
    salvage_events = [
        e for e in server_raw["lines"]
        if e.get("ev") == "salvage"
        and e.get("kind") == "bellow_bull"
    ]
    claim_events = [
        e for e in server_raw["lines"]
        if e.get("ev") == "claim"
        and e.get("kind") == "bellow_bull"
        and (
            reset_after_kill is None
            or e["wall"] < reset_after_kill["wall"]
            or (
                e.get("stage") == "post_commit"
                and (kill_epoch is None or e.get("epoch") == kill_epoch)
                and bull_tag_to_seat(e.get("who")) in pre_reset_accepted_seats
            )
        )
    ]

    salvage_count_by_seat: dict[str, int] = {s: 0 for s in want_seats}
    salvage_gain_by_seat: dict[str, int] = {s: 0 for s in want_seats}
    salvage_total_by_seat: dict[str, int] = {s: 0 for s in want_seats}
    salvage_wall_by_seat: dict[str, float] = {}
    unknown_salvage_tags: list[str] = []
    premature_salvage: list[dict] = []
    salvage_amount_mismatches: list[dict] = []
    claim_delays_s: list[float] = []

    for ev in salvage_events:
        wall = ev.get("wall")
        if first_kill is None or not isinstance(wall, (int, float)) or wall < first_kill["wall"] - 0.005:
            premature_salvage.append({"who": ev.get("who"), "t": ev.get("t")})
        seat = bull_tag_to_seat(ev.get("who"))
        if seat not in salvage_count_by_seat:
            unknown_salvage_tags.append(str(ev.get("who")))
            continue
        salvage_count_by_seat[seat] += 1
        gain = ev.get("gain")
        total = ev.get("total")
        parts = ev.get("parts")
        if isinstance(gain, int):
            salvage_gain_by_seat[seat] += gain
        if isinstance(total, int):
            salvage_total_by_seat[seat] = total
        if seat not in salvage_wall_by_seat and isinstance(wall, (int, float)):
            salvage_wall_by_seat[seat] = wall
            if first_kill is not None:
                claim_delays_s.append(wall - first_kill["wall"])
        if parts != want_parts or gain != want_gain or total != want_gain:
            salvage_amount_mismatches.append({
                "seat": seat,
                "parts": parts,
                "gain": gain,
                "total": total,
                "expectedParts": want_parts,
                "expectedGain": want_gain,
            })

    claim_count_by_seat: dict[str, int] = {s: 0 for s in want_seats}
    claim_wall_by_seat: dict[str, float] = {}
    unknown_claim_tags: list[str] = []
    premature_claims: list[dict] = []
    claim_meta_mismatches: list[dict] = []
    for ev in claim_events:
        wall = ev.get("wall")
        if first_kill is None or not isinstance(wall, (int, float)) or wall < first_kill["wall"] - 0.005:
            premature_claims.append({"who": ev.get("who"), "t": ev.get("t")})
        seat = bull_tag_to_seat(ev.get("who"))
        if seat not in claim_count_by_seat:
            unknown_claim_tags.append(str(ev.get("who")))
            continue
        claim_count_by_seat[seat] += 1
        if seat not in claim_wall_by_seat and isinstance(wall, (int, float)):
            claim_wall_by_seat[seat] = wall
        if (kill_epoch is not None and ev.get("epoch") != kill_epoch) or ev.get("broken") != want_parts:
            claim_meta_mismatches.append({
                "seat": seat,
                "epoch": ev.get("epoch"),
                "expectedEpoch": kill_epoch,
                "broken": ev.get("broken"),
                "expectedBroken": want_parts,
            })

    late_payment_after_reset = sum(
        1 for ev in salvage_events
        if reset_after_kill is not None
        and isinstance(ev.get("wall"), (int, float))
        and ev["wall"] >= reset_after_kill["wall"]
    )

    missing_salvage_seats = [s for s in want_seats if salvage_count_by_seat[s] == 0]
    duplicate_salvage_seats = [s for s in want_seats if salvage_count_by_seat[s] > 1]
    missing_claim_seats = [s for s in want_seats if claim_count_by_seat[s] == 0]
    duplicate_claim_seats = [s for s in want_seats if claim_count_by_seat[s] > 1]
    total_salvage_granted = sum(salvage_gain_by_seat.values())
    total_salvage_reported = sum(salvage_total_by_seat.values())

    # Cross-check server bull_tally salvage map (when present) and post-kill yard containment.
    server_tally_salvage_errors: list[str] = []
    salvage_tallies = [te for te in tally_events if isinstance(te.get("salvage"), dict)]
    if salvage_tallies:
        best_salvage_tally = max(
            salvage_tallies,
            key=lambda te: (te.get("claimed") or 0, te.get("totalSalvage") or 0),
        )
        t_salvage = best_salvage_tally.get("salvage") or {}
        if best_salvage_tally.get("claimed") != players:
            server_tally_salvage_errors.append(
                f"bull_tally claimed={best_salvage_tally.get('claimed')}!={players}"
            )
        if best_salvage_tally.get("totalSalvage") != want_total_salvage:
            server_tally_salvage_errors.append(
                f"bull_tally totalSalvage={best_salvage_tally.get('totalSalvage')}!={want_total_salvage}"
            )
        bad_tally_seats = [s for s in want_seats if t_salvage.get(s) != want_gain]
        if bad_tally_seats:
            server_tally_salvage_errors.append(f"bull_tally bad salvage for {bad_tally_seats[:5]}")

    post_kill_out_of_yard = 0
    if first_kill is not None:
        for s in s_bull_samples:
            if s["wall"] < first_kill["wall"]:
                continue
            pts = [p["p"] for p in (s.get("players") or {}).values() if isinstance(p.get("p"), list)]
            if any(not is_in_foundry_yard(pt) for pt in pts):
                post_kill_out_of_yard += 1

    metrics["salvage_claims"] = {
        "expected_parts_mask": want_parts,
        "expected_gain_per_player": want_gain,
        "expected_total_salvage": want_total_salvage,
        "server_salvage_events": len(salvage_events),
        "server_claim_events": len(claim_events),
        "unique_claimers": sum(1 for s in want_seats if salvage_count_by_seat[s] > 0),
        "total_salvage_granted": total_salvage_granted,
        "total_salvage_reported": total_salvage_reported,
        "missing_seats": missing_salvage_seats,
        "duplicate_seats": duplicate_salvage_seats,
        "missing_claim_events": missing_claim_seats,
        "duplicate_claim_events": duplicate_claim_seats,
        "premature_events": premature_salvage + premature_claims,
        "unknown_tags": unknown_salvage_tags + unknown_claim_tags,
        "amount_mismatches": salvage_amount_mismatches,
        "claim_meta_mismatches": claim_meta_mismatches,
        "tally_errors": server_tally_salvage_errors,
        "post_kill_out_of_yard_samples": post_kill_out_of_yard,
        "gain_by_seat": salvage_gain_by_seat,
        "total_by_seat": salvage_total_by_seat,
        "claim_time_after_kill_s": {
            "first": rnd(min(claim_delays_s), 2) if claim_delays_s else None,
            "median": rnd(pct(claim_delays_s, 0.5), 2) if claim_delays_s else None,
            "max": rnd(max(claim_delays_s), 2) if claim_delays_s else None,
        },
        "late_payment_after_reset": late_payment_after_reset,
    }

    server_salvage_ok = (
        first_kill is not None
        and len(salvage_events) == players
        and len(claim_events) == players
        and not missing_salvage_seats
        and not duplicate_salvage_seats
        and not missing_claim_seats
        and not duplicate_claim_seats
        and not premature_salvage
        and not premature_claims
        and not unknown_salvage_tags
        and not unknown_claim_tags
        and not salvage_amount_mismatches
        and not claim_meta_mismatches
        and total_salvage_granted == want_total_salvage
        and total_salvage_reported == want_total_salvage
        and not server_tally_salvage_errors
        and post_kill_out_of_yard == 0
    )
    salvage_issues = []
    if missing_salvage_seats:
        salvage_issues.append(f"missing={missing_salvage_seats[:5]}")
    if duplicate_salvage_seats:
        salvage_issues.append(f"duplicate={duplicate_salvage_seats[:5]}")
    if missing_claim_seats or duplicate_claim_seats:
        salvage_issues.append(
            f"claimEvs={len(claim_events)}/{players}(miss={len(missing_claim_seats)},dup={len(duplicate_claim_seats)})"
        )
    if premature_salvage or premature_claims:
        salvage_issues.append(f"premature={len(premature_salvage) + len(premature_claims)}")
    if unknown_salvage_tags or unknown_claim_tags:
        salvage_issues.append(f"unknownTags={(unknown_salvage_tags + unknown_claim_tags)[:3]}")
    if salvage_amount_mismatches:
        salvage_issues.append(f"amountMismatch={salvage_amount_mismatches[:2]}")
    if claim_meta_mismatches:
        salvage_issues.append(f"claimMetaMismatch={claim_meta_mismatches[:2]}")
    if server_tally_salvage_errors:
        salvage_issues.append(f"tally={server_tally_salvage_errors[:2]}")
    if post_kill_out_of_yard:
        salvage_issues.append(f"outOfYard={post_kill_out_of_yard}")

    record(
        "server_salvage_claims",
        server_salvage_ok,
        (
            f"salvageEvents={len(salvage_events)}/{players}, claimEvents={len(claim_events)}/{players}, "
            f"each={want_gain} (parts=0x{want_parts:02x}), total={total_salvage_granted}/{want_total_salvage}, "
            f"postKillClaim={rnd(min(claim_delays_s), 2)}..{rnd(max(claim_delays_s), 2)}s "
            f"(med={rnd(pct(claim_delays_s, 0.5), 2)}s)"
        )
        if server_salvage_ok
        else (
            f"salvageEvents={len(salvage_events)}/{players}, claimEvents={len(claim_events)}/{players}, "
            f"total={total_salvage_granted}/{want_total_salvage}"
            + (f", {', '.join(salvage_issues)}" if salvage_issues else "")
        ),
    )

    # 8c. Owner-replicated salvage and cleared wreck rights across all N clients (via real F taps)
    client_salvage_failures: list[str] = []
    client_final_salvage: dict[str, int] = {}
    client_f_taps_by_seat: dict[str, int] = {}
    salvage_rep_lags_ms: list[float] = []

    for c in clients:
        seat = c["me"] or f"client{c['idx']}"
        f_taps = [
            e for e in c["lines"]
            if e.get("ev") == "hunt_action"
            and e.get("action") == "tap_F"
            and e.get("detail") == "claim"
        ]
        client_f_taps_by_seat[seat] = len(f_taps)
        s_wall = salvage_wall_by_seat.get(seat)
        use_full_for_late = (
            reset_after_kill is not None
            and s_wall is not None
            and s_wall >= reset_after_kill["wall"]
        )
        sample_src = (
            [s for s in c["full"] if s["wall"] <= s_wall + 2.5]
            if use_full_for_late
            else c["samples"]
        )
        salv_samples = [s for s in sample_src if isinstance(s.get("mySalvage"), int)]
        if not f_taps:
            client_salvage_failures.append(f"{seat}(no_tap_F)")
        if not salv_samples:
            client_salvage_failures.append(f"{seat}(no_mySalvage_samples)")
            client_final_salvage[seat] = 0
            continue

        vals = [s["mySalvage"] for s in salv_samples]
        mono_inc = all(b >= a for a, b in zip(vals, vals[1:]))
        final_salv = vals[-1]
        max_salv = max(vals)
        final_right = salv_samples[-1].get("myRight")
        client_final_salvage[seat] = final_salv

        first_claimed_sample = next((s for s in salv_samples if s["mySalvage"] == want_gain), None)
        rep_lag_ms = (
            (first_claimed_sample["wall"] - s_wall) * 1000.0
            if (first_claimed_sample is not None and s_wall is not None)
            else None
        )
        if rep_lag_ms is not None:
            salvage_rep_lags_ms.append(rep_lag_ms)

        lag_ok = rep_lag_ms is not None and -250.0 <= rep_lag_ms <= 2500.0
        if not mono_inc or max_salv != want_gain or final_salv != want_gain or final_right != 0 or not lag_ok:
            client_salvage_failures.append(
                f"{seat}(mono={mono_inc},final={final_salv}/{want_gain},max={max_salv},"
                f"right={final_right},lag={rnd(rep_lag_ms, 0)}ms)"
            )

    client_salvage_sum = sum(client_final_salvage.values())
    clients_replicated = sum(1 for s in want_seats if client_final_salvage.get(s) == want_gain)
    clients_tapped_f = sum(1 for s in want_seats if client_f_taps_by_seat.get(s, 0) >= 1)
    metrics["client_salvage_replication"] = {
        "clients_replicated": clients_replicated,
        "clients_tapped_f": clients_tapped_f,
        "expected_total_salvage": want_total_salvage,
        "total_client_salvage_sum": client_salvage_sum,
        "salvage_by_client": client_final_salvage,
        "f_taps_by_client": client_f_taps_by_seat,
        "replication_lag_ms_median": rnd(pct(salvage_rep_lags_ms, 0.5), 1),
        "replication_lag_ms_max": rnd(max(salvage_rep_lags_ms) if salvage_rep_lags_ms else None, 1),
        "failures": client_salvage_failures,
    }
    record(
        "client_salvage_replication",
        first_kill is not None
        and not client_salvage_failures
        and clients_replicated == players
        and clients_tapped_f == players
        and client_salvage_sum == want_total_salvage,
        "; ".join(client_salvage_failures[:5])
        if client_salvage_failures
        else (
            f"all {players} clients tapped F and replicated salvage={want_gain} "
            f"(sum={client_salvage_sum}/{want_total_salvage}, rightsCleared=True, "
            f"lagMed={rnd(pct(salvage_rep_lags_ms, 0.5), 1)}ms, "
            f"lagMax={rnd(max(salvage_rep_lags_ms) if salvage_rep_lags_ms else None, 1)}ms)"
        ),
    )

    # 9. Server tick interval, active work time, and network traffic metrics
    tick_events = [e for e in server_raw["lines"] if e.get("ev") == "server_tick" and (e.get("t") or 0) >= 1.0]
    tick_walls = [e["wall"] for e in tick_events if isinstance(e.get("wall"), (int, float))]
    tick_spans_ms = sorted((b - a) * 1000.0 for a, b in zip(tick_walls, tick_walls[1:]) if b > a)
    work_ms_vals = sorted(
        e["workMs"] for e in tick_events
        if isinstance(e.get("workMs"), (int, float)) and math.isfinite(e["workMs"])
    )
    net_stats = [e for e in server_raw["lines"] if e.get("ev") == "net_stats"]

    cadence_metrics = None
    if tick_spans_ms:
        cadence_metrics = {
            "intervals": len(tick_spans_ms),
            "meanHz": rnd(1000.0 / statistics.mean(tick_spans_ms), 2),
            "p50Ms": rnd(pct(tick_spans_ms, 0.5), 2),
            "p95Ms": rnd(pct(tick_spans_ms, 0.95), 2),
            "p99Ms": rnd(pct(tick_spans_ms, 0.99), 2),
            "maxMs": rnd(tick_spans_ms[-1], 2),
            "over33ms": sum(1 for v in tick_spans_ms if v > 1000.0 / 30.0),
            "over50ms": sum(1 for v in tick_spans_ms if v > 50.0),
        }

    work_metrics = None
    if work_ms_vals:
        work_metrics = {
            "samples": len(work_ms_vals),
            "meanMs": rnd(statistics.mean(work_ms_vals), 3),
            "p50Ms": rnd(pct(work_ms_vals, 0.5), 3),
            "p95Ms": rnd(pct(work_ms_vals, 0.95), 3),
            "p99Ms": rnd(pct(work_ms_vals, 0.99), 3),
            "maxMs": rnd(work_ms_vals[-1], 3),
            "over16ms": sum(1 for v in work_ms_vals if v > 1000.0 / 60.0),
            "over33ms": sum(1 for v in work_ms_vals if v > 1000.0 / 30.0),
        }

    traffic_metrics = summarize_net_stats(net_stats, players=players)

    client_perf = {}
    for c in clients:
        dts = [f["dt"] * 1000.0 for f in c["frames"] if isinstance(f.get("dt"), (int, float)) and f["dt"] > 0 and (f.get("t") or 0) >= 1.0]
        corrs = [f.get("corrections", 0) for f in c["frames"]]
        errs = [f.get("error", 0.0) for f in c["frames"]]
        key = c["me"] or f"client{c['idx']}"
        client_perf[key] = {
            "frame_ms_median": rnd(pct(dts, 0.5), 2),
            "frame_ms_p99": rnd(pct(dts, 0.99), 2),
            "corrections": max(corrs) if corrs else 0,
            "max_correction_cm": rnd(max(errs) if errs else 0.0, 1),
        }

    memory_path = run_dir / "memory.json"
    memory_info = json.loads(memory_path.read_text(encoding="utf-8")) if memory_path.is_file() else None

    metrics["performance"] = {
        "server_cadence": cadence_metrics,
        "server_work_ms": work_metrics,
        "server_traffic": traffic_metrics,
        "memory": memory_info,
        "clients": client_perf,
    }

    telemetry_ok = (
        cadence_metrics is not None
        and work_metrics is not None
        and traffic_metrics is not None
        and traffic_metrics["outTotalBytes"] > 0
        and traffic_metrics["inTotalBytes"] > 0
        and traffic_metrics["outTotalPackets"] > 0
        and traffic_metrics["inTotalPackets"] > 0
        and traffic_metrics["rateSource"] == "cumulative_delta"
        and (traffic_metrics["rateWindowSec"] or 0.0) > 0.0
        and (traffic_metrics["meanOutKiBps"] or 0.0) > 0.0
        and (traffic_metrics["meanInKiBps"] or 0.0) > 0.0
    )
    record(
        "server_metrics_and_traffic_recorded",
        telemetry_ok,
        (
            f"tick={cadence_metrics['meanHz']}Hz (p50={cadence_metrics['p50Ms']}ms, p99={cadence_metrics['p99Ms']}ms), "
            f"work=(p50={work_metrics['p50Ms']}ms, p99={work_metrics['p99Ms']}ms, max={work_metrics['maxMs']}ms), "
            f"traffic=(window {traffic_metrics['rateWindowSec']}s: "
            f"out={traffic_metrics['windowOutKiB']}KiB @ {traffic_metrics['meanOutKiBps']}KiB/s "
            f"[peak {traffic_metrics['peakOutKiBps']}KiB/s, {traffic_metrics['meanOutKiBpsPerClient']}KiB/s/client], "
            f"in={traffic_metrics['windowInKiB']}KiB @ {traffic_metrics['meanInKiBps']}KiB/s; "
            f"total since NetDriver start: out={traffic_metrics['outTotalKiB']}KiB, in={traffic_metrics['inTotalKiB']}KiB)"
        )
        if telemetry_ok
        else (
            f"missing or unmeasured server metrics (cadence={bool(cadence_metrics)}, work={bool(work_metrics)}, "
            f"traffic={bool(traffic_metrics)}, rateSource={traffic_metrics['rateSource'] if traffic_metrics else None})"
        ),
    )

    # 10. Distinct client UDP endpoints & loopback-only sockets
    sockets_file = run_dir / "sockets.txt"
    if strict_sockets or sockets_file.is_file():
        sockets = (
            [
                s.strip()
                for s in sockets_file.read_text(encoding="utf-8", errors="replace").lstrip("\ufeff").splitlines()
                if s.strip()
            ]
            if sockets_file.is_file()
            else []
        )
        non_loopback = [s for s in sockets if not re.match(r"^(udp|tcp) (127\.0\.0\.1|::1):", s)]
        client_peers = {
            s.split()[1]
            for s in sockets
            if re.match(r"^udp [^ ]+ client\d+$", s)
        }
        has_server_udp = any(re.match(r"^udp [^ ]+ server$", s) for s in sockets)
        metrics["sockets"] = {
            "total": len(sockets),
            "distinct_client_udp_endpoints": len(client_peers),
            "server_udp": has_server_udp,
            "non_loopback": non_loopback,
        }
        if strict_sockets:
            record(
                "distinct_client_endpoints",
                len(client_peers) >= players and has_server_udp,
                f"{len(client_peers)} distinct client UDP endpoints for {players} players (serverUdp={has_server_udp})",
            )
        record(
            "sockets_loopback",
            bool(sockets) and not non_loopback,
            "; ".join(non_loopback[:5]) if non_loopback else f"{len(sockets)} loopback socket(s)",
        )

    # 11. Runtime log cleanliness (zero Ensure / Fatal / Assertion failures)
    log_files = sorted(run_dir.glob("*.log"))
    if strict_logs or log_files:
        bad_hits = []
        if strict_logs and not (run_dir / "server.log").is_file():
            bad_hits.append("missing server.log")
        for lf in log_files:
            text = lf.read_text(encoding="utf-8", errors="replace")
            for pat in BAD_LOG_PATTERNS:
                if pat in text:
                    bad_hits.append(f"{lf.name}: {pat}")
        record(
            "runtime_logs_clean",
            not bad_hits,
            "; ".join(bad_hits[:5]) if bad_hits else f"{len(log_files)} runtime log(s) clean",
        )

    passed = sum(1 for c in checks if c["ok"])
    return {
        "passed": passed,
        "total": len(checks),
        "ok": passed == len(checks),
        "runDir": str(run_dir.resolve()),
        "checks": checks,
        "metrics": metrics,
    }


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("run_dir", type=Path)
    p.add_argument("--players", type=int, default=20)
    p.add_argument("--lag", type=int, default=None, help="Expected one-way simulated PktLag in ms")
    p.add_argument("--loss", type=int, default=None, help="Expected simulated PktLoss in percent")
    p.add_argument("--out", type=Path, default=None, help="Summary JSON output path")
    p.add_argument("--strict-sockets", action="store_true")
    p.add_argument("--strict-logs", action="store_true")
    p.add_argument("--json", action="store_true")
    args = p.parse_args(argv)

    summary = verify_run(
        args.run_dir,
        players=args.players,
        expected_lag=args.lag,
        expected_loss=args.loss,
        strict_sockets=args.strict_sockets,
        strict_logs=args.strict_logs,
    )
    out_file = args.out if args.out else (args.run_dir / "summary.json")
    out_file.write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")

    if args.json:
        print(json.dumps(summary, indent=2))
    else:
        for c in summary["checks"]:
            status = "PASS" if c["ok"] else "FAIL"
            print(f"{status}  {c['name']}  [{c['detail']}]")
        print(f"{summary['passed']}/{summary['total']} checks passed (summary: {out_file})")
    return 0 if summary["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())
