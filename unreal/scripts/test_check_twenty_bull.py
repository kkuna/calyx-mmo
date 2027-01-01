"""Unit tests for check_twenty_bull.py (no UE or running gameplay required)."""
from __future__ import annotations

import json
import math
from pathlib import Path
import tempfile
import unittest

import check_twenty_bull as checker


def seat_to_bull_tag(seat_idx: int) -> str:
    return chr(ord("A") + seat_idx) if seat_idx <= 1 else f"P{seat_idx + 1}"


def write_valid_run(
    run_dir: Path,
    players: int = 20,
    lag: int = 60,
    loss: int = 1,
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
) -> None:
    run_dir.mkdir(parents=True, exist_ok=True)
    max_hp = checker.scale_max_hp(players)
    valve_max = checker.scale_valve_hp(max_hp)
    scaled_val = override_scaled if override_scaled is not None else players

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

    # Simulate 25 snapshots over 2.5s (0.1s each), boss killed at step 20 (t=2.0s).
    active_attackers = [i for i in range(players) if i != omit_hit_seat]
    base_share = max_hp // len(active_attackers)
    rem = max_hp - base_share * len(active_attackers)

    contrib_by_seat = {s: 0 for s in seats}
    hp = max_hp
    # Spread hits across steps 4..20 so every attacker lands multiple real hits (raw <= 46).
    per_seat_remaining = {}
    for k, i in enumerate(active_attackers):
        per_seat_remaining[i] = base_share + (1 if k < rem else 0)

    # Server ticks at 60 Hz over 2.5s
    for tick_i in range(150):
        t = round(tick_i / 60.0, 3)
        server_events.append({
            "ev": "server_tick", "t": t, "wall": round(base_wall + t, 4),
            "dt": round(1.0 / 60.0, 6), "workMs": 2.35,
        })

    net_stat_steps = (24,) if single_net_stats_sample else (10, 20, 24)

    for step in range(25):
        t = round(step * 0.1, 3)
        w = round(base_wall + t, 4)
        wp = 0 if step < 2 else 1
        boss_x = 180500.0 if (freeze_boss or step < 4) else (180500.0 - min(step - 3, 16) * 25.0)
        boss_y = 0.0 if (freeze_boss or step < 4) else (math.sin(step * 0.3) * 40.0)

        if 4 <= step <= 20 and not omit_kill:
            for i in active_attackers:
                s = seats[i]
                left = per_seat_remaining[i]
                if left <= 0:
                    continue
                if step == 20:
                    # Drain exact remaining HP in legal chunks <= 80.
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
                            "part": -1, "weak": 0, "hp": hp, "maxHp": max_hp, "broken": 0, "epoch": 1,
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
                            "part": -1, "weak": 0, "hp": hp, "maxHp": max_hp, "broken": 0, "epoch": 1,
                        })
        elif omit_kill and step == 4:
            hp = max_hp - 400

        dead = 1 if (not omit_kill and hp == 0) else 0
        phase = "Idle" if step < 4 else ("Dead" if dead else "Pursue")

        if dead and step == 20:
            kill_p = override_kill_participants if override_kill_participants is not None else len(active_attackers)
            server_events.append({
                "ev": "kill", "t": t, "wall": w, "kind": "bellow_bull",
                "by": "A", "participants": kill_p, "broken": 0, "resetSec": 25.0, "epoch": 1,
            })
            server_events.append({
                "ev": "bull_tally", "t": t, "wall": w, "final": 0, "epoch": 1,
                "scaled": scaled_val, "maxHp": max_hp, "hp": 0, "dead": 1, "broken": 0,
                "participants": kill_p, "totalContrib": sum(contrib_by_seat.values()),
                "players": dict(contrib_by_seat),
            })

        bull_obj = {
            "p": [round(boss_x, 1), round(boss_y, 1), 0.0], "yaw": 180.0,
            "hp": hp, "maxHp": max_hp, "lvHp": valve_max, "lvMaxHp": valve_max,
            "rvHp": valve_max, "rvMaxHp": valve_max, "broken": 0,
            "scaled": scaled_val, "participants": sum(1 for v in contrib_by_seat.values() if v > 0),
            "dead": dead, "phase": phase, "cast": "None", "down01": 1.0 if dead else 0.0, "epoch": 1,
        }
        players_obj = {
            s: {
                "seat": i, "p": positions[s], "yaw": 0.0, "hp": 100,
                "wp": wp, "aim": 1 if wp == 1 else 0, "atk": step, "down": 0,
                "contrib": contrib_by_seat[s],
            }
            for i, s in enumerate(seats)
        }
        server_events.append({
            "ev": "hunt", "t": t, "wall": w, "role": "server", "me": "server",
            "elapsed": t, "ms": 16.67, "workMs": 2.3, "bull": bull_obj,
            "nPlayers": players, "players": players_obj,
        })
        if step in net_stat_steps:
            # Mirror real UE headless net_stats where inBps/outBps are 0 and cumulative counts advance.
            server_events.append({
                "ev": "net_stats", "t": t, "wall": w, "role": "server", "final": 1 if step == 24 else 0,
                "conns": players, "inBps": 0, "outBps": 0,
                "inBytes": 10000 + (step + 1) * 2457, "outBytes": 50000 + (step + 1) * 19660,
                "inPkts": 100 + (step + 1) * 40, "outPkts": 200 + (step + 1) * 120,
                "inLost": 1, "outLost": 2,
            })

        # Clients observe with ~90 ms lag
        cw = round(w + 0.09, 4)
        for i, s in enumerate(seats):
            client_events[i + 1].append({
                "ev": "hunt", "t": t, "wall": cw, "role": "client", "me": s,
                "elapsed": t, "phase": "victory_hold" if dead else "engage",
                "ms": 33.33, "corr": 1 if i % 4 == 0 else 0, "corrMax": 12.0 if i % 4 == 0 else 0.0,
                "bull": bull_obj, "nPlayers": players, "players": players_obj,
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
            write_valid_run(run_dir)
            res = checker.verify_run(run_dir, players=20, expected_lag=60, expected_loss=1, strict_sockets=True, strict_logs=True)
            self.assertTrue(res["ok"], res["checks"])
            self.assertEqual(res["passed"], res["total"])
            self.assertEqual(res["metrics"]["bull_scaling"]["server_max_hp"], 18050)
            self.assertEqual(res["metrics"]["server_attack_tally"]["seats_with_hits"], 20)
            self.assertEqual(res["metrics"]["boss_defeat"]["participants"], 20)
            traffic = res["metrics"]["performance"]["server_traffic"]
            self.assertEqual(traffic["rateSource"], "cumulative_delta")
            self.assertEqual(traffic["rateWindowSec"], 1.4)
            # Cumulative delta across steps 10..24 (dt=1.4s): 14 * 19660 B out, 14 * 2457 B in.
            self.assertEqual(traffic["windowOutBytes"], 14 * 19660)
            self.assertEqual(traffic["windowInBytes"], 14 * 2457)
            self.assertGreater(traffic["meanOutKiBps"], 190.0)
            self.assertGreater(traffic["meanInKiBps"], 23.0)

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


if __name__ == "__main__":
    unittest.main()
