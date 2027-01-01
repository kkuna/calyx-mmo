"""Unit tests for check_twenty_bull.py (no UE or running gameplay required)."""
from __future__ import annotations

import json
import math
from pathlib import Path
import tempfile
import unittest
from unittest import mock

import check_twenty_bull as checker

# The Bellow-Bull's health when the two recorded runs that are replayed here and in test_check_bull_save.py were fought.
RECORDED_HEALTH = {"SOLO_HP": 1400, "HP_PER_EXTRA_PLAYER": 750, "HP_PER_GROUP_PLAYER": 150}


def seat_to_bull_tag(seat_idx: int) -> str:
    return chr(ord("A") + seat_idx) if seat_idx <= 1 else f"P{seat_idx + 1}"


def find_repo_redrock_run() -> Path | None:
    for parent in Path(__file__).resolve().parents:
        cand = parent / "results" / "redrock-group20-a"
        if (cand / "server.jsonl").is_file():
            return cand
    return None


def write_valid_run(
    run_dir: Path,
    players: int = 20,
    lag: int = 60,
    loss: int = 1,
    broken_mask: int = 3,
    omit_hit_seat: int | None = None,
    override_kill_participants: int | None = None,
    omit_kill: bool = False,
    freeze_boss: bool = False,
    override_scaled: int | None = None,
    override_client_lag: int | None = None,
    non_loopback_socket: bool = False,
    fewer_endpoints: bool = False,
    corrupt_client_line: bool = False,
    fatal_in_log: bool = False,
    artificial_hit_raw: int | None = None,
    single_net_stats_sample: bool = False,
    omit_claim_seats: set[int] | None = None,
    duplicate_claim_seat: int | None = None,
    override_salvage_gain: int | None = None,
    override_salvage_total: int | None = None,
    premature_claim_seat: int | None = None,
    omit_client_salvage_rep_seat: int | None = None,
    keep_client_right_seat: int | None = None,
    omit_client_f_tap_seat: int | None = None,
) -> None:
    run_dir.mkdir(parents=True, exist_ok=True)
    max_hp = checker.scale_max_hp(players)
    valve_max = checker.scale_valve_hp(max_hp)
    scaled_val = override_scaled if override_scaled is not None else players
    want_parts = broken_mask & 0x03
    want_gain = checker.expected_salvage_units(want_parts)
    omit_claims = omit_claim_seats or set()

    seats = [chr(ord("A") + i) for i in range(players)]
    positions = {}
    for i, s in enumerate(seats):
        slot = (i + 1) // 2 if (i % 2 == 1) else -(i // 2)
        ang = math.radians(180.0 + slot * 18.0)
        positions[s] = [
            round(180000.0 + math.cos(ang) * 1650.0, 1),
            round(0.0 + math.sin(ang) * 1650.0, 1),
        ]

    base_wall = 1000.0
    server_events = []
    client_events: dict[int, list[dict]] = {i + 1: [] for i in range(players)}

    for s in seats:
        server_events.append({"ev": "joined", "t": -1.0, "wall": base_wall - 2.0, "who": s})
    server_events.append({
        "ev": "net_config", "t": 0.0, "wall": base_wall,
        "role": "server", "target": "bellow_bull",
        "netServerMaxTickRate": 60, "pktLag": lag, "pktLoss": loss,
        "connections": players, "bullNetUpdateHz": 20.0, "charNetUpdateHz": 60.0,
    })

    for idx, s in enumerate(seats):
        client_events[idx + 1].append({
            "ev": "net_config", "t": 0.05, "wall": base_wall + 0.05,
            "role": "client", "me": s,
            "pktLag": override_client_lag if (override_client_lag is not None and idx == 0) else lag,
            "pktLoss": loss, "connected": 1,
        })

    # Simulate 31 snapshots over 3.0s (0.1s each): boss killed at step 20 (t=2.0s),
    # all N players approach and claim during steps 22..28, settle through step 30.
    active_attackers = [i for i in range(players) if i != omit_hit_seat]
    base_share = max_hp // len(active_attackers)
    rem = max_hp - base_share * len(active_attackers)

    contrib_by_seat = {s: 0 for s in seats}
    salvage_by_seat = {s: 0 for s in seats}
    right_by_seat = {s: 0 for s in seats}
    hp = max_hp
    per_seat_remaining = {}
    for k, i in enumerate(active_attackers):
        per_seat_remaining[i] = base_share + (1 if k < rem else 0)

    # Server ticks at 60 Hz over 3.1s
    for tick_i in range(186):
        t = round(tick_i / 60.0, 3)
        server_events.append({
            "ev": "server_tick", "t": t, "wall": round(base_wall + t, 4),
            "dt": round(1.0 / 60.0, 6), "workMs": 2.35,
        })

    net_stat_steps = (30,) if single_net_stats_sample else (10, 20, 30)
    claim_step_by_idx = {i: 22 + (i % 5) for i in range(players)}
    emitted_claim_tally = False

    for step in range(31):
        t = round(step * 0.1, 3)
        w = round(base_wall + t, 4)
        wp = 0 if step < 2 else 1
        boss_x = 180500.0 if (freeze_boss or step < 4) else (180500.0 - min(step - 3, 16) * 25.0)
        boss_y = 0.0 if (freeze_boss or step < 4) else (math.sin(min(step, 20) * 0.3) * 40.0)

        if 4 <= step <= 20 and not omit_kill:
            for i in active_attackers:
                s = seats[i]
                left = per_seat_remaining[i]
                if left <= 0:
                    continue
                if step == 20:
                    while left > 0 and hp > 0:
                        chunk = min(46, left, hp)
                        hp -= chunk
                        left -= chunk
                        contrib_by_seat[s] += chunk
                        server_events.append({
                            "ev": "attack_accepted", "t": t, "wall": w, "who": s, "weapon": 1, "action": 8,
                        })
                        server_events.append({
                            "ev": "hit", "t": t, "wall": w, "target": "bellow_bull",
                            "by": seat_to_bull_tag(i), "action": "Arrow",
                            "dmg": chunk, "raw": artificial_hit_raw or chunk,
                            "part": -1, "weak": 0, "hp": hp, "maxHp": max_hp,
                            "broken": want_parts, "epoch": 1,
                        })
                    per_seat_remaining[i] = 0
                else:
                    chunk = min(60, left, hp)
                    if chunk > 0:
                        hp -= chunk
                        per_seat_remaining[i] -= chunk
                        contrib_by_seat[s] += chunk
                        server_events.append({
                            "ev": "attack_accepted", "t": t, "wall": w, "who": s, "weapon": 1, "action": 8,
                        })
                        server_events.append({
                            "ev": "hit", "t": t, "wall": w, "target": "bellow_bull",
                            "by": seat_to_bull_tag(i), "action": "Arrow",
                            "dmg": chunk, "raw": artificial_hit_raw or 46,
                            "part": -1, "weak": 0, "hp": hp, "maxHp": max_hp,
                            "broken": want_parts if step >= 15 else 0, "epoch": 1,
                        })
        elif omit_kill and step == 4:
            hp = max_hp - 400

        # Optional premature claim injected before boss death (at step 18)
        if premature_claim_seat is not None and step == 18:
            tag = seat_to_bull_tag(premature_claim_seat)
            server_events.append({
                "ev": "salvage", "t": t, "wall": w, "who": tag,
                "kind": "bellow_bull", "parts": want_parts, "gain": want_gain, "total": want_gain,
            })
            server_events.append({
                "ev": "claim", "t": t, "wall": w, "kind": "bellow_bull",
                "who": tag, "broken": want_parts, "epoch": 1,
            })

        dead = 1 if (not omit_kill and hp == 0) else 0
        phase = "Idle" if step < 4 else ("Dead" if dead else "Pursue")

        if dead and step == 20:
            kill_p = override_kill_participants if override_kill_participants is not None else len(active_attackers)
            for i in active_attackers:
                right_by_seat[seats[i]] = 1
            server_events.append({
                "ev": "kill", "t": t, "wall": w, "kind": "bellow_bull",
                "by": "A", "participants": kill_p, "broken": want_parts, "resetSec": 25.0, "epoch": 1,
            })
            server_events.append({
                "ev": "bull_tally", "t": t, "wall": w, "final": 0, "epoch": 1,
                "scaled": scaled_val, "maxHp": max_hp, "hp": 0, "dead": 1, "broken": want_parts,
                "participants": kill_p, "totalContrib": sum(contrib_by_seat.values()),
                "claimed": 0, "totalSalvage": 0,
                "players": dict(contrib_by_seat), "salvage": dict(salvage_by_seat),
            })

        # Post-kill approach & individual F claims during steps 22..27
        if dead and step >= 21:
            for i, s in enumerate(seats):
                ring_r = 240.0 + (i // 8) * 85.0
                ang = math.radians(180.0 + (i - players / 2.0) * 14.0)
                if salvage_by_seat[s] > 0:
                    # Step back slightly once claimed
                    positions[s] = [round(boss_x + math.cos(ang) * 560.0, 1), round(boss_y + math.sin(ang) * 560.0, 1)]
                else:
                    positions[s] = [round(boss_x + math.cos(ang) * ring_r, 1), round(boss_y + math.sin(ang) * ring_r, 1)]

            for i, s in enumerate(seats):
                if i in omit_claims:
                    continue
                if step == claim_step_by_idx[i]:
                    tag = seat_to_bull_tag(i)
                    gain_val = override_salvage_gain if (override_salvage_gain is not None and i == 0) else want_gain
                    total_val = override_salvage_total if (override_salvage_total is not None and i == 0) else gain_val
                    if omit_client_f_tap_seat != i:
                        client_events[i + 1].append({
                            "ev": "hunt_action", "t": t, "wall": round(w - 0.04, 4),
                            "me": s, "phase": "claim_salvage", "action": "tap_F", "detail": "claim",
                        })
                    server_events.append({
                        "ev": "salvage", "t": t, "wall": w, "who": tag,
                        "kind": "bellow_bull", "parts": want_parts, "gain": gain_val, "total": total_val,
                    })
                    server_events.append({
                        "ev": "claim", "t": t, "wall": w, "kind": "bellow_bull",
                        "who": tag, "broken": want_parts, "epoch": 1,
                    })
                    salvage_by_seat[s] = total_val
                    right_by_seat[s] = 0

                if duplicate_claim_seat == i and step == claim_step_by_idx[i] + 1:
                    tag = seat_to_bull_tag(i)
                    server_events.append({
                        "ev": "salvage", "t": t, "wall": w, "who": tag,
                        "kind": "bellow_bull", "parts": want_parts, "gain": want_gain, "total": want_gain * 2,
                    })
                    server_events.append({
                        "ev": "claim", "t": t, "wall": w, "kind": "bellow_bull",
                        "who": tag, "broken": want_parts, "epoch": 1,
                    })
                    salvage_by_seat[s] = want_gain * 2

            if not emitted_claim_tally and sum(1 for v in salvage_by_seat.values() if v > 0) == players:
                emitted_claim_tally = True
                server_events.append({
                    "ev": "bull_tally", "t": t, "wall": w, "final": 0, "epoch": 1,
                    "scaled": scaled_val, "maxHp": max_hp, "hp": 0, "dead": 1, "broken": want_parts,
                    "participants": len(active_attackers), "totalContrib": sum(contrib_by_seat.values()),
                    "claimed": sum(1 for v in salvage_by_seat.values() if v > 0),
                    "totalSalvage": sum(salvage_by_seat.values()),
                    "players": dict(contrib_by_seat), "salvage": dict(salvage_by_seat),
                })

        lv_hp = 0 if (want_parts & 0x01) and step >= 15 else valve_max
        rv_hp = 0 if (want_parts & 0x02) and step >= 15 else valve_max
        bull_obj = {
            "p": [round(boss_x, 1), round(boss_y, 1), 0.0], "yaw": 180.0,
            "hp": hp, "maxHp": max_hp, "lvHp": lv_hp, "lvMaxHp": valve_max,
            "rvHp": rv_hp, "rvMaxHp": valve_max, "broken": want_parts if step >= 15 else 0,
            "scaled": scaled_val, "participants": sum(1 for v in contrib_by_seat.values() if v > 0),
            "dead": dead, "phase": phase, "cast": "None", "down01": 1.0 if dead else 0.0, "epoch": 1,
        }
        server_players_obj = {
            s: {
                "seat": i, "p": positions[s], "yaw": 0.0, "hp": 100,
                "wp": wp, "aim": 1 if (wp == 1 and not dead) else 0, "atk": step, "down": 0,
                "contrib": contrib_by_seat[s],
                "salvage": salvage_by_seat[s],
                "hasRight": right_by_seat[s],
            }
            for i, s in enumerate(seats)
        }
        client_players_obj = {
            s: {
                "seat": i, "p": positions[s], "yaw": 0.0, "hp": 100,
                "wp": wp, "aim": 1 if (wp == 1 and not dead) else 0, "atk": step, "down": 0,
                "contrib": -1,
            }
            for i, s in enumerate(seats)
        }
        server_events.append({
            "ev": "hunt", "t": t, "wall": w, "role": "server", "me": "server",
            "elapsed": t, "ms": 16.67, "workMs": 2.3, "bull": bull_obj,
            "nPlayers": players, "players": server_players_obj,
        })
        if step in net_stat_steps:
            server_events.append({
                "ev": "net_stats", "t": t, "wall": w, "role": "server", "final": 1 if step == 30 else 0,
                "conns": players, "inBps": 0, "outBps": 0,
                "inBytes": 10000 + (step + 1) * 2457, "outBytes": 50000 + (step + 1) * 19660,
                "inPkts": 100 + (step + 1) * 40, "outPkts": 200 + (step + 1) * 120,
                "inLost": 1, "outLost": 2,
            })

        # Clients observe with ~90 ms lag
        cw = round(w + 0.09, 4)
        for i, s in enumerate(seats):
            my_salv = 0 if omit_client_salvage_rep_seat == i else salvage_by_seat[s]
            my_right = 1 if (keep_client_right_seat == i and dead) else right_by_seat[s]
            c_phase = ("claimed_hold" if my_salv > 0 else "claim_salvage") if dead else "engage"
            client_events[i + 1].append({
                "ev": "hunt", "t": t, "wall": cw, "role": "client", "me": s,
                "elapsed": t, "phase": c_phase,
                "ms": 33.33, "corr": 1 if i % 4 == 0 else 0, "corrMax": 12.0 if i % 4 == 0 else 0.0,
                "mySalvage": my_salv, "myRight": my_right,
                "bull": bull_obj, "nPlayers": players, "players": client_players_obj,
            })
            client_events[i + 1].append({
                "ev": "frame", "t": t, "wall": cw, "dt": 0.03333,
                "corrections": 1 if i % 4 == 0 else 0, "error": 12.0 if i % 4 == 0 else 0.0,
            })

    (run_dir / "server.jsonl").write_text(
        "\n".join(json.dumps(e) for e in server_events) + "\n", encoding="utf-8"
    )
    for idx, evs in client_events.items():
        text = "\n".join(json.dumps(e) for e in evs) + "\n"
        if corrupt_client_line and idx == players:
            text += '{"ev":"hunt","truncated":\n'
        (run_dir / f"client{idx}.jsonl").write_text(text, encoding="utf-8")

    # Loopback sockets.txt
    sock_lines = []
    n_eps = players - 1 if fewer_endpoints else players
    for i in range(n_eps):
        ip = "192.168.1.50" if (non_loopback_socket and i == 0) else "127.0.0.1"
        sock_lines.append(f"udp {ip}:{52000 + i} client1")
    sock_lines.append("udp 127.0.0.1:17857 server")
    (run_dir / "sockets.txt").write_text("\n".join(sock_lines) + "\n", encoding="utf-8")

    (run_dir / "server.log").write_text(
        "LogCalyx: Display: Ensure condition failed: fake\n" if fatal_in_log else "LogCalyx: Display: Clean run\n",
        encoding="utf-8",
    )


class TestCheckTwentyBull(unittest.TestCase):
    def test_valid_20_player_run_passes_all_checks(self):
        with tempfile.TemporaryDirectory() as td:
            run_dir = Path(td)
            write_valid_run(run_dir, players=20, broken_mask=3)
            res = checker.verify_run(run_dir, players=20, expected_lag=60, expected_loss=1, strict_sockets=True, strict_logs=True)
            self.assertTrue(res["ok"], res["checks"])
            self.assertEqual(res["passed"], 14)
            self.assertEqual(res["total"], 14)
            self.assertEqual(res["metrics"]["bull_scaling"]["server_max_hp"], checker.scale_max_hp(20))
            self.assertEqual(res["metrics"]["server_attack_tally"]["seats_with_hits"], 20)
            self.assertEqual(res["metrics"]["boss_defeat"]["participants"], 20)
            salv = res["metrics"]["salvage_claims"]
            self.assertEqual(salv["expected_gain_per_player"], 3)
            self.assertEqual(salv["expected_total_salvage"], 60)
            self.assertEqual(salv["server_salvage_events"], 20)
            self.assertEqual(salv["server_claim_events"], 20)
            self.assertEqual(salv["unique_claimers"], 20)
            self.assertEqual(salv["total_salvage_granted"], 60)
            self.assertEqual(salv["total_salvage_reported"], 60)
            crep = res["metrics"]["client_salvage_replication"]
            self.assertEqual(crep["clients_replicated"], 20)
            self.assertEqual(crep["clients_tapped_f"], 20)
            self.assertEqual(crep["total_client_salvage_sum"], 60)
            traffic = res["metrics"]["performance"]["server_traffic"]
            self.assertEqual(traffic["rateSource"], "cumulative_delta")
            self.assertEqual(traffic["rateWindowSec"], 2.0)
            self.assertEqual(traffic["windowOutBytes"], 20 * 19660)
            self.assertEqual(traffic["windowInBytes"], 20 * 2457)
            self.assertGreater(traffic["meanOutKiBps"], 190.0)
            self.assertGreater(traffic["meanInKiBps"], 23.0)

    def test_valid_solo_group_and_varying_broken_valve_salvage_totals(self):
        cases = [
            (1, 0, 1, 1),   # solo, 0 valves broken -> 1 each, 1 total
            (4, 1, 2, 8),   # 4-player group, 1 valve broken -> 2 each, 8 total
            (20, 2, 2, 40), # 20-player, 1 valve broken -> 2 each, 40 total
        ]
        for players, mask, want_each, want_total in cases:
            with self.subTest(players=players, mask=mask):
                with tempfile.TemporaryDirectory() as td:
                    run_dir = Path(td)
                    write_valid_run(run_dir, players=players, broken_mask=mask)
                    res = checker.verify_run(run_dir, players=players, expected_lag=60, expected_loss=1, strict_sockets=True, strict_logs=True)
                    self.assertTrue(res["ok"], res["checks"])
                    self.assertEqual(res["metrics"]["salvage_claims"]["expected_gain_per_player"], want_each)
                    self.assertEqual(res["metrics"]["salvage_claims"]["total_salvage_granted"], want_total)
                    self.assertEqual(res["metrics"]["client_salvage_replication"]["total_client_salvage_sum"], want_total)

    def test_fails_on_partial_claims(self):
        with tempfile.TemporaryDirectory() as td:
            run_dir = Path(td)
            write_valid_run(run_dir, omit_claim_seats={19})
            res = checker.verify_run(run_dir, players=20, expected_lag=60, expected_loss=1, strict_sockets=True, strict_logs=True)
            self.assertFalse(res["ok"])
            failed = {c["name"] for c in res["checks"] if not c["ok"]}
            self.assertIn("server_salvage_claims", failed)
            self.assertIn("client_salvage_replication", failed)
            self.assertEqual(res["metrics"]["salvage_claims"]["unique_claimers"], 19)
            self.assertEqual(res["metrics"]["salvage_claims"]["missing_seats"], ["T"])
            self.assertEqual(res["metrics"]["salvage_claims"]["total_salvage_granted"], 57)

    def test_fails_on_missing_all_claims(self):
        with tempfile.TemporaryDirectory() as td:
            run_dir = Path(td)
            write_valid_run(run_dir, omit_claim_seats=set(range(20)))
            res = checker.verify_run(run_dir, players=20, expected_lag=60, expected_loss=1, strict_sockets=True, strict_logs=True)
            self.assertFalse(res["ok"])
            failed = {c["name"] for c in res["checks"] if not c["ok"]}
            self.assertEqual(failed, {"server_salvage_claims", "client_salvage_replication"})
            self.assertEqual(res["metrics"]["salvage_claims"]["unique_claimers"], 0)
            self.assertEqual(res["metrics"]["salvage_claims"]["total_salvage_granted"], 0)

    def test_fails_on_replayed_duplicate_claim(self):
        with tempfile.TemporaryDirectory() as td:
            run_dir = Path(td)
            write_valid_run(run_dir, duplicate_claim_seat=0)
            res = checker.verify_run(run_dir, players=20, expected_lag=60, expected_loss=1, strict_sockets=True, strict_logs=True)
            self.assertFalse(res["ok"])
            failed = {c["name"] for c in res["checks"] if not c["ok"]}
            self.assertIn("server_salvage_claims", failed)
            self.assertIn("client_salvage_replication", failed)
            self.assertEqual(res["metrics"]["salvage_claims"]["duplicate_seats"], ["A"])
            self.assertEqual(res["metrics"]["salvage_claims"]["server_salvage_events"], 21)

    def test_fails_on_wrong_salvage_gain_or_returned_total(self):
        for kw in ({"override_salvage_gain": 1}, {"override_salvage_total": 99}):
            with self.subTest(kw=kw):
                with tempfile.TemporaryDirectory() as td:
                    run_dir = Path(td)
                    write_valid_run(run_dir, **kw)
                    res = checker.verify_run(run_dir, players=20, expected_lag=60, expected_loss=1, strict_sockets=True, strict_logs=True)
                    self.assertFalse(res["ok"])
                    failed = {c["name"] for c in res["checks"] if not c["ok"]}
                    self.assertIn("server_salvage_claims", failed)
                    self.assertTrue(res["metrics"]["salvage_claims"]["amount_mismatches"])

    def test_fails_on_premature_claim_before_boss_kill(self):
        with tempfile.TemporaryDirectory() as td:
            run_dir = Path(td)
            write_valid_run(run_dir, premature_claim_seat=0, omit_claim_seats={0})
            res = checker.verify_run(run_dir, players=20, expected_lag=60, expected_loss=1, strict_sockets=True, strict_logs=True)
            self.assertFalse(res["ok"])
            failed = {c["name"] for c in res["checks"] if not c["ok"]}
            self.assertIn("server_salvage_claims", failed)
            self.assertTrue(res["metrics"]["salvage_claims"]["premature_events"])

    def test_fails_on_missing_owner_replication_uncleared_right_or_no_f_tap(self):
        for kw in (
            {"omit_client_salvage_rep_seat": 5},
            {"keep_client_right_seat": 7},
            {"omit_client_f_tap_seat": 11},
        ):
            with self.subTest(kw=kw):
                with tempfile.TemporaryDirectory() as td:
                    run_dir = Path(td)
                    write_valid_run(run_dir, **kw)
                    res = checker.verify_run(run_dir, players=20, expected_lag=60, expected_loss=1, strict_sockets=True, strict_logs=True)
                    self.assertFalse(res["ok"])
                    failed = {c["name"] for c in res["checks"] if not c["ok"]}
                    self.assertEqual(failed, {"client_salvage_replication"})

    def test_fails_when_only_one_net_stats_sample_cannot_measure_rates(self):
        with tempfile.TemporaryDirectory() as td:
            run_dir = Path(td)
            write_valid_run(run_dir, single_net_stats_sample=True)
            res = checker.verify_run(run_dir, players=20, expected_lag=60, expected_loss=1, strict_sockets=True, strict_logs=True)
            self.assertFalse(res["ok"])
            failed = {c["name"] for c in res["checks"] if not c["ok"]}
            self.assertIn("server_metrics_and_traffic_recorded", failed)
            traffic = res["metrics"]["performance"]["server_traffic"]
            self.assertEqual(traffic["rateSource"], "unavailable")
            self.assertIsNone(traffic["meanOutKiBps"])

    def test_fails_when_one_player_never_lands_a_hit(self):
        with tempfile.TemporaryDirectory() as td:
            run_dir = Path(td)
            write_valid_run(run_dir, omit_hit_seat=19)
            res = checker.verify_run(run_dir, players=20, expected_lag=60, expected_loss=1, strict_sockets=True, strict_logs=True)
            self.assertFalse(res["ok"])
            failed = {c["name"] for c in res["checks"] if not c["ok"]}
            self.assertIn("all_players_individually_attacking", failed)
            self.assertIn("max_participants_and_boss_defeat", failed)

    def test_fails_when_boss_not_killed(self):
        with tempfile.TemporaryDirectory() as td:
            run_dir = Path(td)
            write_valid_run(run_dir, omit_kill=True)
            res = checker.verify_run(run_dir, players=20, expected_lag=60, expected_loss=1, strict_sockets=True, strict_logs=True)
            self.assertFalse(res["ok"])
            failed = {c["name"] for c in res["checks"] if not c["ok"]}
            self.assertIn("max_participants_and_boss_defeat", failed)
            self.assertIn("server_salvage_claims", failed)

    def test_fails_when_boss_never_moved(self):
        with tempfile.TemporaryDirectory() as td:
            run_dir = Path(td)
            write_valid_run(run_dir, freeze_boss=True)
            res = checker.verify_run(run_dir, players=20, expected_lag=60, expected_loss=1, strict_sockets=True, strict_logs=True)
            self.assertFalse(res["ok"])
            failed = {c["name"] for c in res["checks"] if not c["ok"]}
            self.assertIn("max_participants_and_boss_defeat", failed)

    def test_fails_on_wrong_scaling_or_wrong_network_settings(self):
        with tempfile.TemporaryDirectory() as td:
            run_dir = Path(td)
            write_valid_run(run_dir, override_scaled=19, override_client_lag=0)
            res = checker.verify_run(run_dir, players=20, expected_lag=60, expected_loss=1, strict_sockets=True, strict_logs=True)
            self.assertFalse(res["ok"])
            failed = {c["name"] for c in res["checks"] if not c["ok"]}
            self.assertIn("bull_scaling_to_n", failed)
            self.assertIn("network_settings_verified", failed)

    def test_fails_on_non_loopback_or_fewer_endpoints(self):
        with tempfile.TemporaryDirectory() as td:
            run_dir = Path(td)
            write_valid_run(run_dir, non_loopback_socket=True, fewer_endpoints=True)
            res = checker.verify_run(run_dir, players=20, expected_lag=60, expected_loss=1, strict_sockets=True, strict_logs=True)
            self.assertFalse(res["ok"])
            failed = {c["name"] for c in res["checks"] if not c["ok"]}
            self.assertIn("sockets_loopback", failed)
            self.assertIn("distinct_client_endpoints", failed)

    def test_fails_on_malformed_jsonl_or_fatal_log_or_artificial_damage(self):
        with tempfile.TemporaryDirectory() as td:
            run_dir = Path(td)
            write_valid_run(run_dir, corrupt_client_line=True, fatal_in_log=True, artificial_hit_raw=9999)
            res = checker.verify_run(run_dir, players=20, expected_lag=60, expected_loss=1, strict_sockets=True, strict_logs=True)
            self.assertFalse(res["ok"])
            failed = {c["name"] for c in res["checks"] if not c["ok"]}
            self.assertIn("logs_complete", failed)
            self.assertIn("runtime_logs_clean", failed)
            self.assertIn("all_players_individually_attacking", failed)

    @mock.patch.multiple(checker, **RECORDED_HEALTH)
    def test_original_redrock_group20_a_passes_prior_12_and_fails_only_claims(self):
        run_dir = find_repo_redrock_run()
        if run_dir is None:
            self.skipTest("results/redrock-group20-a not present")
        res = checker.verify_run(run_dir, players=20, expected_lag=60, expected_loss=1, strict_sockets=True, strict_logs=True)
        self.assertFalse(res["ok"])
        self.assertEqual(res["passed"], 12)
        self.assertEqual(res["total"], 14)
        failed = {c["name"] for c in res["checks"] if not c["ok"]}
        self.assertEqual(failed, {"server_salvage_claims", "client_salvage_replication"})
        self.assertEqual(res["metrics"]["salvage_claims"]["expected_gain_per_player"], 3)
        self.assertEqual(res["metrics"]["salvage_claims"]["expected_total_salvage"], 60)
        self.assertEqual(res["metrics"]["salvage_claims"]["server_salvage_events"], 0)


if __name__ == "__main__":
    unittest.main()
