# Scrap-Hound Hunt Encounter Specification

> **Trial notes.** These describe the first engine comparison. See the current [machine data](../Calyx/Config/Machines.json), [shared hunt](../Calyx/Source/Calyx/ReachMachine.cpp) and [Hound](../Calyx/Source/Calyx/ScrapHound.cpp).

Authoritative UE 5.9 C++ encounter design for `AScrapHound` and `UHuntPlayerComponent` in `Calyx`. Aligned with [01-vision-world-and-zones.md](../../docs/01-vision-world-and-zones.md) (Machine Bestiary: Scrap-Hound) and [02-gameplay-systems.md](../../docs/02-gameplay-systems.md) (weakpoints, part breaking, dynamic 1–20 player scaling, personal participation loot).

---

## 1. Arena, Spawn & Collider Geometry

- **Actor spawn**: Parent spawns `AScrapHound` at `(300, 0, 0)`, yaw `180°`, ground pivot `Z = 0`, local `+X` forward (facing `-X` toward player spawns at `(-900, -150, 95)` and `(-470, 400, 95)`).
- **Open arena radius**: `1400 cm` (14 m) centered on `HomeLocation` captured in `BeginPlay()`. Movement is clamped inside `ArenaRadius`, keeping a 4 m buffer inside the 21 m clearing boundary walls.
- **Collision volumes (both traceable on `ECC_Visibility`, `ECC_Camera` ignored)**:
  - `TorsoCollider` (`UBoxComponent`, tag `"Torso"`): local `(0, 0, 95)`, half-extent `(84, 44, 56)` → local X `[-84, +84]`, Y `[-44, +44]`, Z `[39, 151]`. `QueryAndPhysics`, blocks `ECC_Visibility` and `ECC_Pawn` while alive; `NoCollision` while dead so players walk cleanly up to claim loot.
  - `JawCollider` (`USphereComponent`, tag `"JawSpring"`): local `(112, 0, 90)`, radius `34 cm` → local X `[78, +146]`, Y `[-34, +34]`, Z `[56, 124]`. `QueryOnly`, blocks `ECC_Visibility` while alive; `NoCollision` while dead. Protrudes ahead of `TorsoCollider` (`+84`) so frontal, angled, and side traces aimed at the jaw hit `JawCollider` cleanly and unambiguously (`IsJawHit(Hit)` checks `Hit.GetComponent() == JawCollider`).
- **Visual component**: `UScrapHoundVisualComponent` created via `CreateDefaultSubobject` and attached to `Root` at `(0, 0, 0)`. Driven purely from replicated state on non-dedicated-server clients via `UpdatePose(Dt, SpeedCmPerSec, Windup01, Swipe01, Stun01, Death01, bBroken)` and `PlayHit(bWeakSpot)`. Dedicated servers skip all visual work.

---

## 2. Encounter State Machine & Timings

| Phase | Duration | Server Behavior | Transitions |
| --- | --- | --- | --- |
| `Patrol` | Continuous | Cycles 4 scavenge waypoints around `HomeLocation` at `165 cm/s` with `1.85 s` scavenge pauses. Waypoints stay east/north/south of `(300, 0)` so initial player spawns remain outside `DetectRadius` (`640 cm`). | Proximity (`<= 640 cm`) or first `ServerHit` → `Chase`. |
| `Chase` | Continuous | Picks primary target by accumulated threat + proximity hysteresis; turns at `240 °/s`, chases at `435 cm/s` (vs player `550 cm/s` jog), maintains `140 cm` standoff inside `1400 cm` arena. | Within engage range (`250 cm` intact / `195 cm` broken) and facing within `38°` → `Windup`. No valid target in `1550 cm` leash for `5.5 s` → `Patrol` (heals after `3.0 s` out of combat). |
| `Windup` | `0.85 s` | Readable jaw-ratchet telegraph (`Windup01()` ramps `0 -> 1`). Softly tracks target (`135 °/s`) for the first `58%` (`~0.49 s`), then locks heading so side-steps evade cleanly. | `t >= 0.85 s` → `Swipe1`. |
| `Swipe1` | `0.38 s` | Short forward lunge (`300 cm/s` intact, `175 cm/s` broken) for `0.20 s`. Frontal cleave at `t = 0.14 s`: `290 cm` reach / `62°` half-angle / `18 dmg` when intact; `220 cm` reach / `52°` half-angle / `14 dmg` when jaw is broken. | `t >= 0.38 s` → `Swipe2` if jaw intact, else directly to `Cooldown`. |
| `Swipe2` | `0.42 s` | Intact jaw only. Slight re-aim (`110 °/s`) for `0.12 s`, lunge, wider follow-up cleave at `t = 0.18 s`: `305 cm` reach / `68°` half-angle / `22 dmg`. | `t >= 0.42 s` → `Cooldown`. |
| `Cooldown` | `1.25 s` (double) / `1.05 s` (single) | Stationary recovery window; slowly faces target (`95 °/s`). Clear punish window for melee and bow aim. | Timer expires → `Chase`. |
| `Stagger` | `3.20 s` | Immediately interrupts any active phase (including `Windup`, `Swipe1`, `Swipe2`) the moment `JawHp` reaches `0`. Immobilized and unable to attack. | `t >= 3.20 s` → `Chase`. |
| `Dead` | `25.0 s` | Collapses; collision disabled so participants can walk in and claim loot (`LootClaimRadius = 420 cm`). | `t >= 25.0 s` → `ServerResetEncounter()` (restores scaled HP/JawHP, clears participants/claims/threat, teleports to home, returns to `Patrol`). |

---

## 3. Damage, Weakpoint & 1–20 Player Scaling

- **Base player weapons** (from parent `ACalyxCharacter`): Spear = `18` (`0.62 s` CD), Bow = `12` (`0.85 s` CD).
- **Jaw Spring weakpoint**:
  - While `JawHp > 0`, hits with `bJaw == true` deal `1.75×` damage (Spear `32`, Bow `21`) to both `Hp` and `JawHp` (`bLastWeak = true`).
  - Reaching `JawHp == 0` breaks the jaw spring: emits `break` telemetry, triggers `3.20 s` `Stagger` (unless the same hit kills the hound), shortens `Swipe1` reach (`290 -> 220 cm`), reduces `Swipe1` damage (`18 -> 14`), and permanently disables `Swipe2` for the rest of the encounter.
  - Subsequent hits to `JawCollider` after the break still register as normal `1.0×` hits (`bLastWeak = false`) rather than whiffing.
- **Dynamic 1–20 player HP scaling**:
  - Formula: `MaxHp(N) = 220 + (N - 1) * 120 + max(0, N - 2) * 30`, `MaxJawHp(N) = round(MaxHp(N) * 0.30)`.
  - Sample table:
    - **1 player**: `MaxHp = 220`, `MaxJawHp = 66`
    - **2 players**: `MaxHp = 340`, `MaxJawHp = 102`
    - **5 players**: `MaxHp = 790`, `MaxJawHp = 237`
    - **10 players**: `MaxHp = 1540`, `MaxJawHp = 462`
    - **20 players**: `MaxHp = 3040`, `MaxJawHp = 912`
  - Before combat (`Patrol`), pools track active players in the clearing (`[1..20]`). Mid-combat, additional players scale `MaxHp`/`MaxJawHp` up while preserving remaining HP percentages; pools never scale down mid-fight.

---

## 4. Player State, Loot Claim, Mantle Equip & Defeat (`UHuntPlayerComponent`)

- Attached by parent via `CreateDefaultSubobject<UHuntPlayerComponent>` on `ACalyxCharacter` (`SetIsReplicatedByDefault(true)`, non-ticking).
- **Replicated state**: `Hp` (`0..100`, max `100`), `bHasMantle`, `bEquipped`, `bInvulnerable`.
- **Interact (`ServerInteract()`)**:
  1. Searches for the nearest defeated `AScrapHound` within `420 cm` where the caller participated in the kill (`Participants`) and has not yet claimed (`!ClaimedBy`).
  2. On valid claim: records one-time claim on that kill, sets `bHasMantle = true`, auto-equips `bEquipped = true`, emits `claim` and `equip`, and applies visual via `USeekerAppearanceComponent::SetMantleEquipped(true)`.
  3. Otherwise, if `bHasMantle == true`: toggles `bEquipped = !bEquipped`, emits `equip`, and applies visual on listen server + all clients via `OnRep_Mantle` calling `FindComponentByClass<USeekerAppearanceComponent>()->SetMantleEquipped(bEquipped)`.
  4. Ownership and equipped state are replicated independently per player and persist across defeat/respawn.
- **Defeat & safe respawn**:
  - Reaching `Hp == 0` sets `bInvulnerable = true`, stops movement immediately, emits `player_defeat`, and schedules `ServerRespawn()` after `1.50 s`.
  - `ServerRespawn()` restores `Hp = 100`, teleports to the player's captured spawn point (or an arena-safe offset `1100 cm` away from a living hound if the hound is camping spawn), grants `3.00 s` temporary invulnerability (`bInvulnerable`), and emits `player_respawn`.

---

## 5. Network Efficiency

- `AScrapHound`: `SetNetUpdateFrequency(20.f)`, `SetMinNetUpdateFrequency(4.f)`, `bAlwaysRelevant = true`. Phase progress (`Windup01`, `Swipe01`) is computed locally from replicated `(Phase, PhaseSerial, PhaseStartServerTime, PhaseDuration)` — zero per-tick property updates during windup, swipe, stagger, or death. Client movement smoothly interpolates `ReplicatedMovement` via `PostNetReceiveLocationAndRotation()`.
- `UHuntPlayerComponent`: `bCanEverTick = false`; properties replicate strictly on damage, defeat/respawn, invulnerability expiry, loot claim, or mantle toggle.
- Hit feedback (`LastDamage`, `bLastWeak`, `LastHitTime`, `LastHitDir`, `LastHitLocation` on `AScrapHound`; `LastDamage`, `LastHitTime`, `LastDamageDir` on `UHuntPlayerComponent`) is delivered via reliable multicasts only on actual hits.

---

## 6. Telemetry Contract (`FCalyxTelemetry::Event`)

All events follow `CalyxWorld.cpp`'s JSONL envelope `{"ev":"<kind>","t":<sec>,"wall":<sec>,<fields>}`.

| Event `ev` | Emitted On | Fields | Meaning |
| --- | --- | --- | --- |
| `hit` | Server | `"target":"hound","by":"A","dmg":21,"raw":12,"weak":1,"hp":319,"maxHp":340,"jawHp":81,"maxJawHp":102,"broken":0` | Authoritative damage landed on `AScrapHound`. |
| `hit` | Server | `"target":"player","who":"A","dmg":18,"hp":82,"maxHp":100,"swipe":1` | Authoritative swipe damage landed on a player (`swipe`: `1` or `2`). |
| `phase` | Server | `"from":"Patrol","to":"Chase","hp":340,"maxHp":340,"jawHp":102,"maxJawHp":102,"broken":0,"players":2,"reset":0` | Hound AI state transition (`reset:1` on 25s post-death reset). |
| `saw_phase` | Client | `"from":"Windup","to":"Swipe1","hp":260,"jawHp":42,"broken":0` | Client observed replicated phase change in `OnRep_Phase`. |
| `break` | Server | `"part":"jaw_spring","by":"A","hp":235,"maxHp":340,"staggerSec":3.20` | Jaw spring snapped; second swipe disabled and stagger triggered. |
| `kill` | Server | `"by":"A","participants":2,"broken":1,"resetSec":25.0` | Hound reached `0 HP` and entered `Dead` loot window. |
| `claim` | Server | `"who":"A","item":"scrap_hound_mantle","first":1` | Participant claimed loot from defeated hound (`first:1` on initial mantle grant). |
| `equip` | Server | `"who":"A","item":"scrap_hound_mantle","equipped":1,"auto":1` | Authoritative mantle equip/unequip (`auto:1` from claim, `auto:0` from toggle). |
| `saw_equip` | Client | `"who":"A","item":"scrap_hound_mantle","has":1,"equipped":1` | Client observed replicated mantle state change in `OnRep_Mantle`. |
| `player_defeat` | Server | `"who":"A","respawnSec":1.50` | Player reached `0 HP`; safe respawn scheduled. |
| `player_respawn` | Server | `"who":"A","hp":100,"invulnSec":3.00,"p":[-900.0,-150.0]` | Player restored to `100 HP` at safe location with temporary invulnerability. |
