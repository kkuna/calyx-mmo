# Calyx Unreal Hunt — Desktop HUD Design

## Current Windows game

The [game controls](../README.md#controls) and [current HUD](../Calyx/Source/Calyx/HuntHUD.cpp) are the references for play. The comparison notes below describe an earlier version.

- A saved Seeker's health and active job share the upper left. A compass ribbon in the Reach takes the camera heading and points to people, threats and goals. In the Foundry, the boss uses that space and a circular view shows positions within the arena.
- **M** shows the whole Reach with relief painted from the ground heights. The field map distinguishes the old highway, open trails, Sunreach Camp, the ford relay and unvisited ground. The [western errand](west-reach.md) can be done in either order.
- A right-click on land places a teal pin on the map and compass. The [job panel](../Calyx/Source/Calyx/CalyxJobPanel.cpp) holds it locally while the Seeker is playing. Choosing a job, travelling and clearing a pin are independent actions.
- **J**, **M** and **B** share the journal tabs. At the Lodge board or Nell's forge, the offer opens at the side so the player can still see the person or place they approached. Clues stay in the journal after the brief on-screen message fades.
- **Esc** opens the desktop menu. Display, audio, key bindings, UI scale and camera settings sit over the current view. A saved Seeker can hold **F1** in the field to read the active weapon controls.
- [CalyxTypeface](../Calyx/Source/Calyx/CalyxTypeface.cpp) shares Fira Sans for readable text and Ysabeau SC for headings between Canvas and Slate. The [Noto Sans faces](https://github.com/notofonts/noto-fonts/tree/ffebf8c1ee449e544955a7e813c54f9b73848eac/hinted/ttf) cover additional characters in Seeker names. Slate's default fonts remain available for Arabic and East Asian names. The game ships the local fonts and license notices from `Content/Calyx/Type`.
- [Interface In Game](https://interfaceingame.com/games/horizon-zero-dawn/) supplied reference screens for the balance between exploration, combat and menu information. The map, symbols and UI elements are drawn for Calyx.

---

## Original engine trial


## 1. Visual Direction & Craft Principles
- **Restrained frontier craft meets salvaged geometry:** Follows Calyx's sunlit natural palette and hand-crafted silhouettes without heavy UI chrome, debug telemetry, or tutorial walls.
- **Open viewport first:** Over 90% of the viewport remains completely unobstructed. Peripheral instruments hug the corners with translucent slate-pine scrims and crisp `45°` chamfered corners so sunlit grass, timber, and sky stay readable behind them.
- **Desktop-only clarity (`720p`–`1440p`):** Uses sub-linear viewport scaling `S = clamp(lerp(H / 1080, 1.0, 0.25), 0.72, 1.85)` — producing `0.75×` at `1280×720`, `1.00×` at `1920×1080`, and `1.25×` at `2560×1440` so small keycaps stay sharp at 720p without becoming bulky at 1440p.
- **Engine-native crisp typography:** Renders directly through Unreal's runtime FreeType font cache (`FCanvasTextStringViewItem` + `FSlateFontInfo` on `GEngine->GetMediumFont()`, `/Engine/EngineFonts/Roboto.Roboto`, using `Light` / `Regular` / `Bold` faces at exact point sizes instead of bitmap-scaling a small texture), with automatic offline-font fallback if a non-runtime font is ever substituted.

## 2. Color System (sRGB → Linear Canvas)
All canvas colors are converted through `FLinearColor::FromSRGBColor` so tones remain faithful under Unreal's linear canvas pipeline:

| Role | sRGB Hex | Usage |
| :--- | :--- | :--- |
| **Parchment Ivory** | `#F2ECE0` | Primary typography, weapon silhouettes, reticle core, normal damage numbers |
| **Weathered Ivory** | `#CDC4B3` / `#ACA494` | Secondary objective subtitles, swap hints, quiet keybind footer |
| **Slate-Pine Scrim** | `#0A1314` (`48–72%` α) | Chamfered panel backs, fading objective scrim, dark stroke halos for sky contrast |
| **Verdigris Teal** | `#22726A` → `#44ACA0` → `#8AE4D8` | Player vitality fill, dodge/evade cues, equipped mantle badge, full bow draw, broken jaw tag |
| **Burnished Amber / Copper** | `#A8622E` → `#DAA452` → `#F6D88E` | Objective crests, weakpoint diamond & crit numbers, enemy HP bar, claim prompt |
| **Terracotta Ember** | `#983426` → `#DC6046` → `#F89E80` | Scrap-Hound attack windup telegraph, low player vitality (`≤ 30 HP`), damage flash |

## 3. Screen Architecture & Zones

```text
┌─────────────────────────────────────────────────────────────────────────┐
│ [◆] HUNT THE SCRAP-HOUND                                                │
│     Break the jaw weakpoint · [SPACE] dodge lunges                      │
│     ◇──◇──◇                                                             │
│                                                                         │
│                            SCRAP-HOUND   LUNGE                          │
│                           [━━━━━━░░░░░░]                                │
│                             [━━━━]                                      │
│                                ◈  (jaw weakpoint)                       │
│                                +  (exact camera-trace reticle)          │
│                                                                         │
│                      [F]  CLAIM SCRAP-HOUND MANTLE                      │
│                                                                         │
│ [F] MANTLE ON                                                           │
│ VITALITY           84                                  SPEAR    [ ⚔ ]   │
│ ◆ [━━━━━━━━━━░░░]                                   [Q] BOW             │
│   WASD Move · SHIFT Sprint · SPACE Dodge · E Jump · Q Swap · RMB Aim ·  │
│              LMB Strike · F Mantle · ESC Exit                           │
└─────────────────────────────────────────────────────────────────────────┘
```

### 3.1 Top-Left — Minimal Objective Progression
Tracks the live hunt state (`AScrapHound` status + `UHuntPlayerComponent::bHasMantle` / `bEquipped`) with three Calyx diamond pips (`Hunt → Claim → Equip`):
1. **Hound alive, jaw intact:** `HUNT THE SCRAP-HOUND` — prompts breaking the jaw weakpoint and dodging lunges.
2. **Hound alive, jaw broken (`MaxJawHp > 0 && JawHp <= 0`):** `FINISH THE SCRAP-HOUND` — acknowledges the exposed state in cool teal.
3. **Hound downed, `!bHasMantle`:** `CLAIM THE MANTLE` — guides the player to approach the fallen hound and press `F`.
4. **`bHasMantle && !bEquipped`:** `EQUIP THE MANTLE` — guides pressing `F` to wear the salvaged mantle.
5. **`bHasMantle && bEquipped`:** `HUNT COMPLETE` — settles to `50%` opacity after ~4 seconds so the clearing remains open; notes `[F] toggle`.
6. **No hound present:** Serene fallback (`EMERALD CLEARING`) with no broken or empty enemy UI.

### 3.2 Center — Camera-Trace Precision Reticle
- Always anchored at exact viewport center `(Canvas->SizeX * 0.5, Canvas->SizeY * 0.5)`, matching the camera ray (`Deproject` + `ECC_Visibility` trace).
- **Idle:** Tiny dark-backed ivory diamond center point and four hairline cardinal ticks.
- **Aiming (`RMB`):**
  - **Bow:** Ticks tighten with `PoseInput.Draw` and twin curved draw-tension arcs close smoothly around center (amber while drawing, teal at full draw).
  - **Spear:** Compact ticks with a subtle teal lower guard chevron.
- **Target & Weakpoint Lock:** Warms when tracing an enemy; snaps a crisp amber diamond lock frame when aligned with an intact Scrap-Hound jaw (`(+112, 0, 90)` local).
- **Evade & Hit Confirm:** Softly pulses a teal diamond ring during `ACalyxCharacter::IsDodging()`; flashes crisp diagonal hit-confirm ticks for `0.24 s` on local hits (gold on weakpoint hits).

### 3.3 World-Space Miniature Enemy Readouts (`AScrapHound`)
- **Miniature HP Plate:** Compact `132×5.5` scaled strip projected above local torso `(0, 0, 95) + 78 Z`, with trailing white damage-ghost chunk and `SCRAP-HOUND` header. Fades smoothly between `32 m` and `42 m`, and fades away gracefully after death.
- **Jaw Weakpoint Marker:** Projected at local jaw `(+112, 0, 90)` while `JawHp > 0`. Displays a small dark-backed amber diamond, an integrity arc once damaged, and an expanding ember pulse during windup. Spawns a crisp `JAW BROKEN` callout when `JawHp` hits `0`.
- **Windup Telegraph (`Windup01()`):** A centered terracotta windup bar expands outward beneath the HP bar, flanked by sharp warning chevrons and a `LUNGE` / close-range `DODGE` cue.
- **Floating Damage Numbers:** Ring-buffered per hound (`LastHitTime`, `LastDamage`, `bLastWeak`) so rapid or co-op hits stagger cleanly without overwriting each other. Body hits render in crisp ivory; weakpoint hits render larger in amber-gold with a star diamond and `WEAK` tag.
- **Unclaimed Trophy Waypoint & Prompt:** Displays a small amber diamond waypoint over a downed unclaimed hound at range, and a centered lower-third `[F] CLAIM SCRAP-HOUND MANTLE` pill within `4.2 m`.
- **Practice Post Fallback:** When no `AScrapHound` exists in the world, renders a matching restrained miniature plate and damage readout for `ACalyxPost`.

### 3.4 Bottom-Left — Player Vitals & Mantle Clasp
- Slender chamfered teal vitality bar (`Hp / 100`) with trailing damage-ghost bar, subtle quarter-notches, `VITALITY` / `EVADE` / `FALLEN` status cue, and terracotta pulse below `30 HP`.
- Once `bHasMantle` is true, a compact `[F] MANTLE ON / OFF` clasp badge appears cleanly above the vitality bar (hidden before claim to keep the early screen minimal).

### 3.5 Bottom-Right — Equipped Weapon Module
- Hand-crafted procedural vector spear or recurve bow glyph inside a chamfered crest tile, paired with active weapon title (`SPEAR` / `BOW`), subtle bow draw strip, swap progress sweep, and `[Q]` secondary weapon indicator.

### 3.6 Bottom Edge — Whisper Desktop Keybind Footer
- Single centered hairline row showing desktop keys (`WASD Move · SHIFT Sprint · SPACE Dodge · E Jump · Q Swap · RMB Aim · LMB Strike · F Mantle · ESC Exit`) without any bulky box. Automatically dims from `56%` to `20%` opacity while aiming or during enemy windups.

## 4. Safety & Multiplayer Guarantees
- **No static single-player global collisions:** Per-HUD animation state (trailing ghost bars, damage popup ring buffers, hit confirmations, stage transitions) is keyed in a registry by `TWeakObjectPtr<const ACalyxHUD>` with automatic stale-entry pruning and world/time reset detection — safe for PIE multi-client, splitscreen, respawn, and level reloads.
- **Camera projection safety:** Rejects world points behind or near the camera plane (`Dot(Delta, CamFwd) <= 12 cm`), non-finite projections, `Z <= 0`, and out-of-frustum coordinates before drawing.
- **Null & edge-case resilience:** Safely handles dedicated server early-out, missing `UHuntPlayerComponent` (defaults to `100 HP`, no mantle), zero `MaxHp`/`MaxJawHp` guards, zero hounds in level, and player death (`Hp <= 0`).
