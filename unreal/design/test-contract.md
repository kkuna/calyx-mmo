# UnrealHunt Deterministic Test Contract

> **Trial notes.** These describe the first engine comparison. The [hunt runner](../scripts/hunt.py) and [test player](../Calyx/Source/Calyx/HuntPilot.cpp) define the current checks.

This document defines the runtime integration hooks, mutual telemetry schema, CLI/timing expectations, and offline acceptance criteria for the isolated UE5.9 Calyx ScrapHound hunt (`-HuntTest`).

## 1. Owned Files & Integration Hooks

| File | Owner | Role |
|---|---|---|
| `Calyx/Source/Calyx/HuntPilot.h` | Test harness | Declares `RunHuntPilot` and `SampleHuntServer` |
| `Calyx/Source/Calyx/HuntPilot.cpp` | Test harness | Deterministic 1–20 player input pilot + mutual ~10 Hz telemetry |
| `scripts/check-hunt.mjs` | Test harness | Offline JSONL verifier (zero external deps, nonzero exit on failure) |
| `design/test-contract.md` | Test harness | This contract |

### Required Parent Integration Calls

1. **Client (`ACalyxController::PreProcessInput`)**
   - Guarded by `-HuntTest` and `GameState && GameState->GoTime > 0`.
   - Call `RunHuntPilot(this, static_cast<float>(GameState->GetServerWorldTimeSeconds() - GameState->GoTime), DeltaTime);`
   - `RunHuntPilot` injects standard controller inputs (`Controller->InputKey(FInputKeyEventArgs)` for keys and `MouseX`/`MouseY` axes) so inputs flow through `PlayerInput->ProcessInputStack` into `ACalyxController::PostProcessInput` on the same frame. It works identically on rendered (`-RenderOffscreen`) and headless (`-nullrhi`) clients, with zero teleports, direct damage calls, physics overrides, or RPC cheats.
2. **Server (`ACalyxGameMode::Tick`)**
   - Once `GoTime > 0` and `FCalyxTelemetry::On()` is true, call `SampleHuntServer(GetWorld(), static_cast<float>(Now - GoTime));` at **10 Hz** (every `0.10 s`).

### Assumed Game Class & Input Contracts

- `AScrapHound` (`ScrapHound.h`): floor origin near `(+300, 0, 0)`, local offsets `jaw(+112, 0, 90)` and `torso(0, 0, 95)`, public `int32 Hp, MaxHp, JawHp, MaxJawHp;`, `bool IsDead() const;`. The machine uses replicated attack phases. Player strike progress comes from evaluated procedural animation.
- `UHuntPlayerComponent` (`HuntPlayerComponent.h`): component on `ACalyxCharacter` via `FindComponentByClass<UHuntPlayerComponent>()`, public `int32 Hp; bool bHasMantle, bEquipped;`, `ServerInteract()` triggered by the controller's `F` key handler.
- `ACalyxCharacter`: `uint8 Seat` (`0..19`), `SeatName()` returning `"A"`..`"T"`, `ECalyxWeapon Weapon` (`0 = Spear`, `1 = Bow`), `bool bAiming`, `FCalyxAttack LastAttack`, `UCalyxMovement`.
- **Spawn layout**: Seats `0..19` spawn outside the `X+300` hound in a `10–13 m` (`1000–1300 cm`) ring.
- **Keybindings**: `W/A/S/D` move, `MouseX/MouseY` aim, `Q` swap Spear/Bow, `F` claim/toggle mantle, `E` jump, `Space` dodge, `LeftShift` sprint, `RMB` aim, `LMB` attack.

---

## 2. Deterministic Hunt Automation Phases (`RunHuntPilot`)

Every client runs the same deterministic state machine parameterized by its replicated `Seat` (`0..19`) and player count (`max(replicatedPlayers, -HuntPlayers=N)`):

1. **`init` (`0.0–0.7 s` staggered by seat)**: Holds initial `Spear` pose long enough for ~10 Hz telemetry to record starting state.
2. **`swap_bow`**: Taps `Q` (retrying every `0.75 s` until `Weapon == Bow`).
3. **`bow_jaw`**:
   - Occupies staggered ranged ring slots (`7.8–11.1 m`, 4 concentric bands) with local neighbor separation (`165 cm`).
   - Players spawned behind the hound orbit deterministically onto left/right front flanks (`±22°..78°`) for clean sightlines to `jaw(+112, 0, 90)`.
   - Holds `RMB`, aims along the server's shoulder crosshair ray (with velocity lead for `5200 cm/s` arrows), and taps `LMB` on cooldown (`>= 0.96 s`).
   - Retries with a `±22°` flank angle nudge and `±6 cm` aim Z adjustment if 4 consecutive bow shots do not chip `JawHp`.
   - Dodges (`Space`) if damaged or if the hound charges within `2.9 m`.
4. **`swap_spear` -> `spear_finish` / `bow_finish`** (triggered when `JawHp == 0`, `Hp <= MaxHp/2`, or `18 s` bow timeout):
   - **1–6 players**: all seats act as spear finishers.
   - **7–20 players**: 6 symmetrically spaced seats (`~60°` apart) close in with `LeftShift` sprint to personal melee slots (`165 cm`, tightening to `135 cm` on retry) and swing `Spear` at `torso(0, 0, 95)`. Remaining seats stay in `bow_finish` on the outer ring so melee capsules never jam.
5. **`claim` -> `hold_claimed` -> `toggle_off` -> `hold_unequipped` -> `toggle_on` -> `hold_reequipped` -> `done`** (triggered on `Hound->IsDead()`):
   - Moves to staggered claim rings around the corpse (`155 / 197 / 239 cm`, tightening on retry) and taps `F` every `0.65 s` until `bHasMantle == true` (or `10 s` graceful timeout if a single-claimer drop was claimed by a teammate).
   - Once `bHasMantle == true`, immediately backs away to `420 cm` to clear the corpse for teammates, holds `bEquipped == true` (`0.90 s`), taps `F` to toggle OFF (`bEquipped == false`, retries up to 6x), holds `0.90 s`, taps `F` to toggle ON (`bEquipped == true`, retries up to 6x), holds `1.00 s`, then releases all keys and enters `done`.

---

## 3. Running the test on this PC

Run the launcher in the UnrealHunt directory. It uses the private engine runtime and UDP port 17857 on 127.0.0.1. A scripted test yields if the player opens the interactive launcher. Opening a second copy of the same single-player session is unnecessary.

| Scenario | Command |
| --- | --- |
| Two separate client processes | `python scripts/hunt.py test --players 2 --render 0 --seconds 50` |
| Twenty clients on this PC | `python scripts/hunt.py test --players 20 --render 0 --worlds-per-process 7 --seconds 54` |
| Twenty clients including a rendered view | `python scripts/hunt.py test --players 20 --render 1 --worlds-per-process 10 --seconds 54` |
| Simulated network delay and loss | Add `--lag 60 --loss 1` for 60 ms outgoing delay and 1% loss at both ends. Confirm the packet settings in the engine logs. |
| Visual inspection | Add `--shots` to a separate rendered run. Ignore timing results from captures. |

The server waits for all requested clients to report that they are ready. Each has a separate game world and connection, even when several worlds share one headless process. The rendered client always has its own process. Headless clients keep the clearing collision geometry and skip the meadow's decorative meshes.

The first kill is followed by a 25-second respawn timer. Use a run long enough to see the respawn. Review `performance.json` for the measured interval between client ticks after the first second, frame percentiles, and movement corrections. A rate calculated from the monotonic clock includes stalls that a capped simulation delta could omit.

## 4. Mutual JSONL Telemetry Schema

All records are written via `FCalyxTelemetry::Event`, which prepends `"ev"`, `"t"` (`serverTime - GoTime`), and `"wall"` (`FPlatformTime::Seconds()`).

### `"ev": "hunt"` (Server at 10 Hz via `SampleHuntServer`, Clients at ~10 Hz + edge capture via `RunHuntPilot`)

```json
{
  "ev": "hunt",
  "t": 12.300,
  "wall": 16802948.1234,
  "role": "client",
  "me": "A",
  "elapsed": 12.300,
  "phase": "bow_jaw",
  "ms": 16.67,
  "cpu": 3.40,
  "gpu": 5.10,
  "corr": 0,
  "corrMax": 0.0,
  "hound": {
    "p": [300.0, 0.0, 0.0],
    "yaw": 180.0,
    "hp": 180,
    "maxHp": 300,
    "jawHp": 0,
    "maxJawHp": 80,
    "dead": 0,
    "phase": "Stagger",
    "windup": 0.000
  },
  "nPlayers": 2,
  "players": {
    "A": { "seat": 0, "p": [-750.0, 120.0], "yaw": -8.2, "hp": 100, "wp": 1, "aim": 1, "atk": 4, "strike": -1.000, "mantle": 0, "eq": 0 },
    "B": { "seat": 1, "p": [1100.0, -450.0], "yaw": 152.0, "hp": 100, "wp": 1, "aim": 1, "atk": 3, "strike": -1.000, "mantle": 0, "eq": 0 }
  }
}
```

- On the server (`"role": "server"`, `"me": "server"`), `"phase"`, `"cpu"`, `"gpu"`, `"corr"`, and `"corrMax"` are omitted; `"hound"`, `"nPlayers"`, and `"players"` follow the identical structure.
- `"ev": "hunt_action"` (clients only): milestone log with `"me"`, `"phase"`, `"action"` (`"phase"`, `"tap_Q"`, `"bow_shot"`, `"spear_attack"`, `"tap_Space"`, `"tap_F"`, `"retry_angle"`, `"complete"`), and `"detail"`.

---

## 5. Offline Analyzer CLI & Acceptance Criteria (`scripts/check-hunt.mjs`)

```bash
node scripts/check-hunt.mjs <run-dir> [--players=N] [--out=<path>] [--all-claim] [--strict-sockets] [--json]
```

- **Inputs**: `<run-dir>/server.jsonl`, `<run-dir>/client1.jsonl .. clientN.jsonl`, optional `<run-dir>/sockets.txt`.
- **Outputs**: JSON report written to `<run-dir>/summary.json` (or `--out=<path>`).
- **Exit code**: `0` iff every check passes; `1` if any check fails; `2` on invalid CLI usage.

### Acceptance Criteria

1. `logs_complete`: Server and all `N` clients (`1..20`) exist, logged `>= 15` `hunt` samples spanning `>= 2.0 s`, have distinct seats, and observed all `N` replicated players.
2. `spawn_and_spread`: Players spawned `>= 600 cm` from the hound in distinct slots (`>= 80 cm` pairwise), and during live combat (`N >= 2`) maintained median nearest-neighbor spacing `>= 85 cm` with `< 15%` frames packed inside a `120 cm` centroid radius.
3. `hound_health_agreement`: Server and every client agree on `maxHp > 0`, monotonic non-increasing `hp` reaching `0`, and `>= 98%` causal-window (`[wall - 0.55 s, wall + 0.15 s]`) agreement.
4. `jaw_break_agreement`: Server and every client agree on `maxJawHp > 0`, monotonic non-increasing `jawHp` reaching `0`, `>= 98%` causal-window agreement, and client arrival lag within `[-250 ms, +1000 ms]` of server break.
5. `hound_death_agreement`: Server and every client transition `dead: 0 -> 1`, remain dead until the scheduled respawn, and agree within `[-250 ms, +1000 ms]` of server death.
6. `weapon_swap_agreement`: Every seat swapped to Bow (`wp === 1`) on server, every client observed all durable server weapon states, causal-window agreement `>= 98%`, and exact final `wp` match across all `(client, seat)` views.
7. `combat_flow`: Bow damage chipped `jawHp`, and when practical (`N <= 2` or hound alive `>= 3.0 s` post-break), at least one player closed to `<= 320 cm` with Spear (`wp === 0`).
8. `machine_phase_agreement` checks each client against the observed machine phases, including stagger and death.
9. `attack_poses_evaluated` requires each client to see every player advance through at least two distinct strike times with an observed attack matching the server.
10. `mantle_claim_and_toggle_agreement` checks personal reward claims, removal and re-equipping on the server and every client, including exact final states. The launcher always requests all claims.
11. `respawn_agreement` checks the scheduled restart, full health and spring, and retained personal gear when the test reaches a respawn.
12. `distinct_client_endpoints` requires a server socket and at least one distinct UDP client endpoint per player in strict mode.
13. `sockets_loopback` checks that every sampled UDP binding and TCP listener used by the trial is local to this PC.
