# Combat, Training & Traversal Audio Pass (`UHuntSoundComponent`)

Focused update to the local desktop Unreal 5.9 audio mix in `HuntSoundComponent.h/.cpp` for the replicated combat kit (`UCalyxCombatComponent`), shared practice target (`ACalyxTrainingDummy`), Emerald Reach traversal surfaces (`UReachTraversalComponent`, `WeaverWorkshop`), and returned-guest re-possession (`CalyxGuestWorld.cpp`).

## 1. Reuse & Asset Provenance

All runtime cues use **only** the 24 verified **CC0 1.0** `USoundWave` assets already imported under `/Game/Hunt/Sound/*` (prepared by `scripts/sound_prep.py` from `game/apps/client/public/sfx/`, credited in `game/apps/client/public/sfx/CREDITS.md`):

- **Ambience:** `SW_AmbienceForest` (`ambience_forest.ogg`, AustralWaves)
- **Footsteps:** `SW_StepGrass_0..4` (BigSoundBank `#0854`), `SW_StepTrail_0..2` (BigSoundBank `#3216`)
- **Weapons & Foley:** `SW_WeaponSwap`, `SW_SpearAttack_0..1`, `SW_BowDraw`, `SW_BowRelease_0..1`, `SW_PlayerHurt`, `SW_MantleDrop`, `SW_MantleEquip` (Kenney RPG Audio `cloth_0..3.ogg`, BigSoundBank `#1318`, Freesound `#188821`)
- **Machines & Practice Target:** `SW_HoundTelegraph`, `SW_HoundHit_0..1`, `SW_HoundJawHit`, `SW_HoundJawBreak`, `SW_HoundDown` (Freesound `#209017` + `#188821`, BigSoundBank `#1318` / `#3216`)

[HuntSoundComponent.cpp](../Calyx/Source/Calyx/HuntSoundComponent.cpp) loads two footstep banks. The creek uses the grass bank and the workshop uses the trail bank. Dedicated stone, splash and landing cues need both a new import and changes to the component.

## 2. Bow Draw, Hold, Release & Cancel (Zero Double Releases)

- **Single authoritative trigger:** In normal play (`!IsPracticePilot()`), `UCalyxCombatComponent` calls `ACalyxCharacter::CombatPose` once per authoritative action on both authority (`FlushStepEvents`) and clients (`OnRep_ActionState`), incrementing `LastAttack.Serial` once. `UHuntSoundComponent` keys local weapon releases strictly off `LastAttack.Serial` + `Combat->Action()` and never uses the old `0.24 s` delayed timer or `PoseInput.AttackTime` reset (kept only in the `-CalyxPilot` fallback path).
- **Draw / Hold / Cancel:**
  - `Combat->IsDrawing()` rising edge spawns a tracked 2D `SW_BowDraw` (`0.21` vol) that fades out (`30–50 ms`) immediately on loose, swap, or cancel.
  - Reaching full draw (90%, from where the arrow strikes weak points) plays a short bright catch (`SW_WeaponSwap` at `0.30` vol, `1.62` pitch, over `SW_BowDraw` at `0.14`, `1.22`) and stays silent while held.
  - Thrusts, swings and a released smash sound `0.09 s` before the blow lands. Bolts, lobs and skill arrows sound as they leave. A dodge or a swap before then drops the sound.
  - Cancelling draw without firing, swapping, or dodging plays a quiet low let-down (`0.14` vol, `0.78–0.84` pitch) if draw exceeded `0.15`.
  - Arrow release scales subtly by `PeakDrawAlpha` (`0.27 -> 0.36` vol, `1.07 -> 0.95` pitch); bow skills (`Fire`, `Frost`, `Tear`, `Volley`) play a single distinct release snap (one crisp loose for `Volley` instead of three overlapping bursts).
- **Spear & Shield kit:** Distinct pitch/gain framing for `Thrust1`/`Thrust2`/`Thrust3`, `Lunge`, `Slam` (stronger when `IsActionEmpowered()`), `Taunt` (grounded low brace — deliberately not `SW_HoundTelegraph` so it never mimics enemy danger), `Dome`, Kinetic Guard raise, and blocked-hit catch (`Charge` jump while guarding).

## 3. Practice Target (`ACalyxTrainingDummy`)

- **Telegraph:** Rising edge of `IsWindingUp()` plays `SW_HoundTelegraph` spatially (`0.42`, `0.84–0.90` pitch, `0.90 s` cooldown), scoped to `<= 15.5 m` so players fighting the Scrap-Hound (`~17 m` away) stay uncluttered.
- **Pulse release:** `LastPulseSerial` advance (with `PulseAge < 0.55 s`) plays a weighted stone ground-drop (`SW_PlayerHurt`, `0.46`, `0.82–0.88` pitch, `<= 18.5 m`).
- **Hits & Burn DoTs:** Tracks `LastHitId` with `HitAge < 0.55 s`, honoring `IsWeak()` (crown hit), `Tear` / empowered `Slam` stagger, body hits (`0.32–0.36`), quiet spaced `Fire` burn ticks (`0.15`, `0.45 s` cooldown — no rhythmic pounding), `Down`, and subtle respawn upright latch on `Epoch` recovery. Long-range bow hits by the local player extend audibility to `34 m` via `RecentImpacts()` without double-firing.

## 4. Traversal Step Surfaces

Uses `CharacterMovement->CurrentFloor` (`ImpactPoint.Z` and `GetComponent()`) plus `ReachTrailWeight` matching `EmeraldReach.cpp` (`Worn` + `Paths`), with zero extra line traces:

| Surface | Detection | Active Playback |
| --- | --- | --- |
| **Creek** | Outside clearing (`R > 21 m`) & `FeetZ <= -92 cm` (`WaterLevel = -95 cm`; ford tops sit dry at `-68 cm`) | Damped `SW_StepGrass` (`0.79–0.85` pitch, slower `0.30–0.38 s` wade cadence) |
| **Workshop / Stone** | Redrock court or standing on `WeaverSolid*`, `CalyxFooting::TreadTag()`, or `ReachSolid*` (terrace, stairs, ford, relay plinth, aqueduct steps) | Light `SW_StepTrail` (`1.12–1.19` pitch, `0.17–0.24` vol, no low-end thump) |
| **Trail / Bank** | Creek bank (`FeetZ < -45 cm`) or `ReachTrailWeight > 0.48` (approach trail, clearing scuff, ford/gate/aqueduct paths) | `SW_StepTrail_0..2` (`0.95–1.03` pitch, `0.19–0.26` vol) |
| **Grass** | All other meadow ground | `SW_StepGrass_0..4` (`0.96–1.03` pitch, `0.19–0.27` vol) |

Dodges suppress footsteps for `0.43 s` and play a single quiet cloth burst (`SW_BowDraw` @ `1.22–1.30x`, `0.20` vol).

## 5. Concurrency, Gain & Returned-Guest Re-Possession

- **Separate concurrency pools:** `FootstepConcurrency` (`MaxCount = 2`, `StopOldest`), `LocalCombatConcurrency` (`MaxCount = 3`, `StopOldest`), and `CombatConcurrency` (`MaxCount = 4`, `StopFarthestThenOldest`) keep local cues clear during 20-player fights.
- **Crowd control:** Global world hit floor (`0.10 s`), subtle back-to-back overlap trim (`0.85x` within `0.25 s`), remote player cues capped to `<= 12 m` with `0.42 s` global cooldown and suppressed while the local player just acted (`0.25 s`).
- **Returned guests:** Component tick stays enabled on all non-dedicated clients. Losing local control resets ambience, draw audio, and all diff trackers cleanly; gaining or regaining local possession re-seeds state, starts ambience (with up to 3 spaced retries if audio initializes slightly late), and applies a `0.35 s` possession-sync grace window so restored weapons, mantles, or partial HP never burst phantom cues on rejoin.

## 6. Remaining Audio Follow-Ups (Separate Asset/Script Pass)

1. Start with the local `step_stone_0..4.ogg`, `step_water_0..3.ogg` and `land_water_0..2.ogg` clips. Add the chosen cues to [sound preparation](../scripts/sound_prep.py) and run [sound import](../scripts/sound_import.py). Load the new banks in `UHuntSoundComponent` and select them in `PlayStepForSurface`. Keep the current cues as fallbacks. Compare [Fab samples](../../art/README.md#sound-effects) only where the recordings leave a gap.
2. Audition interactively in the desktop client without `-nosound` (automated checks run `-nosound`).
