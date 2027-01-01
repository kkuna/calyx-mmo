# 05 — Craft, Visuals, Audio and Game Feel

> *"Learn new words — you can only ask for what you can imagine."*
>
> Calyx is a Windows desktop game in **Unreal Engine 5.9** for up to **20 friends**, played with keyboard and mouse. No mobile version is planned.

We want a lush landscape, rich color, grounded motion and characters you can tell apart. Every section below separates what is **implemented now** from what is **planned**. Judge quality by playing from the normal player camera, not from code or headless checks alone.

Three craft threads shape our shared vocabulary across art, animation, audio and feel.

- [Kevin Ngo's visual examples](https://x.com/kevin_t_ngo/status/2136180513711026574) give the team shared words for describing a frame across lighting, exposure, atmosphere, material response and silhouettes.
- [Ziwen's graphics and animation guide](https://x.com/ziwenxu_/status/2132028116604178724) connects lighting, materials, rigging, animation and sound into one coherent standard.
- [Ziwen's game feel and multiplayer guide](https://x.com/ziwenxu_/status/2129076297951322265) connects player input, combat feedback, network latency and frame pacing.

---

## 1. Visuals, lighting and materials

### Visual review

Compare the same camera positions at the same resolution (`1920 × 1080`) before and after any art, lighting or material change, using the [reference observations](01-vision-world-and-zones.md#5-visual-direction) and the Unreal playtest checklist in [craft-review.md](../unreal/design/craft-review.md). Capture from the running Windows Unreal client with the normal third-person player camera. Close-ups help track down a stretched texture chart or clipping strap, yet players should see the improvement while moving, aiming and fighting.

1. **Overlook and opening sightline** · Start still at the clearing entry, pan across the broken aqueduct and look back toward the trees, testing with the HUD both on and off. Check whether the broken span, sandstone mesas and distant peak draw the eye past the Scrap-Hound, whether path, meadow, woods, arches and ridges separate cleanly, whether ambient occlusion grounds joints and arches, and whether sunlit leaves hold their color instead of washing white.
2. **Character orbit, gear fit and identity** · Orbit the camera around the stationary Seeker. Look for grounded posture, weight on both feet, a readable face and distinct light response across skin, cloth, leather, glazed ceramic plates and metal. Check that the spear, bow, folding Kinetic Shield, quiver, satchel, jaw-spring mantle and loom pieces (reed crown and spool guards) clear the collar, shoulders and arms in motion. Run a **two-player mixed-equipment silhouette check** from normal play distance so two Seekers with distinct faces, hair, complexions and worn pieces read clearly as individuals.
3. **Movement, terrain contact and repetition** · Walk (`X`), jog, sprint, jump, dodge and alternate `A` and `D` quickly across the meadow, creek ford, relay stairs and weaver's terrace. Watch for planted feet on flat ground, slopes and risers, fast-reversal steadiness, contact shadows grounding the meadow, foliage shimmer, obvious repeated textures or shapes, abrupt LOD pops and matching surface footsteps. Check creek reflection direction, shoreline transitions, wading depth and slope blending as water and terrain shaders mature.
4. **Combat, relay signal and party sightlines** · Swap between Spear and Bow (`Q`), test the 4 skills per kit (`1`–`4`), aim at the Scrap-Hound's jaw spring while it moves, dodge a lunge and break the coil. Verify that the reticle highlight, hit confirm, skill effects, recoil, disabled second swipe and shorter reach agree. Claim and toggle the mantle (`F`) and test loom pieces (`C`) in front of a second player so both cameras confirm the changes cleanly, and check that enemy warnings remain readable in a crowd. Inspect the woken relay ring from both directions against a bright sky so the amber signal holds without bleaching nearby stone.
5. **Startup, frame pacing and network stability** · Measure startup time alongside a timed performance pass without screenshot capture because saving high-resolution frames stalls the game thread. When testing 60 FPS headroom, run a dedicated rendered pass with a frame cap higher than 60 FPS. Track average FPS, `p99` frame duration in milliseconds, `1% low` FPS (average of the slowest 1% of frames), monotonic client tick intervals and movement corrections using `scripts/hunt.py` and `scripts/check-hunt.mjs` ([test-contract.md](../unreal/design/test-contract.md)). Compare runs on the same PC and graphics preset.

### Lighting, atmosphere and materials

The game targets DirectX 12 with Shader Model 6 (`DefaultEngine.ini`) and assembles Emerald Reach lighting, vista and scenery in [EmeraldReach.cpp](../unreal/Calyx/Source/Calyx/EmeraldReach.cpp), [ReachLighting.cpp](../unreal/Calyx/Source/Calyx/ReachLighting.cpp), [reach.md](../unreal/design/reach.md), [reach-lighting.md](../unreal/design/reach-lighting.md) and [vista.md](../unreal/design/vista.md).

Short names used below: LOD is level of detail, a simpler mesh for distance. ORM is one texture holding occlusion, roughness and metalness. WPO is world position offset, the shader motion behind wind. HISM is the engine's batching for repeated meshes. VSM is Virtual Shadow Maps.

| Craft area | Plain-English meaning | Implemented now | Planned |
| --- | --- | --- | --- |
| **Linear HDR and ACES tone mapping** | Converts bright sunlight and glowing cores to monitor colors without neon blowout or crushed darks. | Extended luminance range, locked auto-exposure, lifted film toe for deep shade, low vignette, motion blur disabled and restrained bloom. | Per-biome color grading LUTs and live tuning of selective bloom on weakpoints, skills and vaults. |
| **Software Lumen GI and SkyLight bounce** | Shadows pick up sky and ground bounce light instead of collapsing to flat black. | Software Lumen GI and reflections with mesh distance fields (`HardwareRayTracing` and static lighting off), real-time movable `USkyLightComponent` with warm meadow bounce, raised skylight leaking (`0.16`) and two local bounce spotlights (`WeaverBounce` shadowed, `WeaverCloth` fill) lighting the shaded workshop terrace and loom. | Smooth light transitions into dark Forge-Vaults and Cradle Bunker 09, plus live exposure tuning under the workshop cloth. |
| **Virtual Shadow Maps and contact shadows** | Sharp shadows near the Seeker, softer shadows farther away and grounded small foliage without floating or striping. | Virtual Shadow Maps enabled, late-afternoon directional sun with reduced specular scale on upward grass normals, short contact shadows for shadowless grass, WPO wind cutoffs (`2000–4500 cm`) and rigid shadow caching on pines and bushes (`EShadowCacheInvalidationBehavior::Rigid`) while oaks keep moving shadows. | Local shadow-casting campfires and Forge-Vault lights, plus Nanite fallback for pines/bushes if wide camera cuts ever trigger VSM queue warnings. |
| **Ambient occlusion** | Soft darkening where walls meet, under arches and inside machine joints so geometry carries weight. | Baked occlusion in ORM textures alongside Software Lumen GI, vertex-color stone shading and aqueduct weathering stains (`ReachVista`). | Live visual review under arches, workshop eaves and machine joints as new zones and creatures land. |
| **Height fog and aerial perspective** | Sunlit haze separates foreground woods, mid-ground ruins and distant peaks so a compact valley reads as deep. | `USkyAtmosphereComponent`, `UVolumetricCloudComponent`, `UExponentialHeightFogComponent` with warm late-summer dust tint, volumetric fog enabled for light shafts around the arches, plus `ReachVista` sandstone mesas, conifer spurs, valley mist and waterfall spray. | Biome fog palettes for Redrock Ruins, Frostveil Ridge and Signal Crater, plus a volumetric fog toggle for lower presets. |
| **PBR materials, identity and terrain blending** | Surfaces respond distinctly to light while individual Seekers and biome terrain stay legible without stretched textures. | Unreal ORM maps (green-down normals) at `4096²` on Seeker and Scrap-Hound and `2048²` on the mantle, `SeekerKin` distinct faces, hair, complexions and markings for guests, and the saved Seeker's own choices ([kin.md](../unreal/design/kin.md)), `WeaverKitComponent` reed crown and spool guards ([fitting.md](../unreal/design/fitting.md)), `SeekerArmoryComponent` folding shield and quiver ([armory.md](../unreal/design/armory.md)), vertex-color masks on stone/ground/foliage and red poppies kept outside the hunting ring. | Multi-layer terrain slope and height blending across cliffs and peaks, close-up detail maps for skin, cloth and leather, repaired Seeker upper-arm UVs ([seeker.md](../unreal/design/seeker.md)) and a subtle Fresnel rim inside dim vaults. |
| **Foliage, Nanite, living valley and landmarks** | Dense swaying meadows, crafted structures and horizon silhouettes that guide navigation by sight. | Nanite on masonry, rock, land, workshop stone/frame/cloth and heavy Scrap-Hound hulls. Oaks and pines use authored LODs and wind cutoffs with zero explicit HISM cull distance, while bushes and meadow plants use HISM cull distances and stay out of Lumen's distance-field scene. The 24 m broken aqueduct, weaver's workshop ([workshop.md](../unreal/design/workshop.md)), working creek Reedbinder ([reedbinder.md](../unreal/design/reedbinder.md)) and standing relay ring with three wakeable guide beacons ([relay.md](../unreal/design/relay.md)) are wired and loaded in the clearing. | Live player-camera polish on relay sky contrast, Reedbinder glaze/water rings and workshop exposure, plus the valley landmarks, which stand as plain shapes today (the dish, the Titan, the Crater beam). |
| **Combat VFX, time of day, decals and water** | Readable skill shapes, shifting daylight, translucent creek edges and scorch marks that ground big hits. | `CalyxBattleFx` shader-driven shapes for the skills of all five weapons plus weakpoint hoops using distinct silhouettes and player turquoise/gold separate from enemy red/ember warnings ([battlefx.md](../unreal/design/battlefx.md)). Static late-afternoon sun, waterfall spray and opaque creek plane. | Server-synced 45-minute day/night cycle turning on Sunreach lanterns and glowing machine eyes at dusk, pooled decals for fire blasts and slams, and depth-based translucent water with shoreline foam. |

---

## 2. Movement, combat and game feel

Responsiveness lives in 30–200 ms micro-timings and clear anticipation, active and recovery phases. Keep combat readable from the normal player camera and never let client polish alter authoritative server timing.

| Feel system | Plain-English meaning | Implemented now | Target and planned work |
| --- | --- | --- | --- |
| **Ground acceleration, walk and facing** | Snappy starts, crisp stops, deliberate walking and natural turns instead of icy skating or robotic snapping. | `UCalyxMovement` configures `185 cm/s` walk (`X`), `550 cm/s` jog, `735 cm/s` sprint (`Shift`, stamina-gated), `3800 cm/s²` acceleration, `4400 cm/s²` braking, `760 °/s` yaw turn rate, `480 cm/s` jump and `0.3` air control, choosing a deterministic camera-away turn near `180°` reversals. | Tune walk-to-jog transitions and turn feel across steep slopes and stairs in live play. |
| **Procedural stride, footing and gear grip** | Feet plant cleanly on flat and sloped ground through fast reversals while torso, arms and hands follow weight and mounts. | `CalyxAnim` blends 8-way jog clips and 16 walk clips with world-space hip/chest/arm springs, ball-of-foot locking (`calyx.FootLock`, `calyx.Torso`, `calyx.Grip`), weapon grips and `CalyxFooting` per-foot ground traces (`calyx.Footing`, up to 4 traces per visible hunter within `18–24 m`, tread support on the workshop stair) ([movement.md](../unreal/design/movement.md), [footing.md](../unreal/design/footing.md)). | Visually inspect stair clearance, foot contact, shoulder motion on quick turns, and glove grip. Compare the result with motion matching only if needed. |
| **Input buffering** | Pressing attack, skill, swap, guard or dodge just before recovery ends triggers on the first legal frame. | `UCalyxCombatComponent` and `Config/Weapons.json` implement a **180 ms input buffer** for primary attacks, skills (`1`–`4`), weapon swap (`Q`) and shield guard (`RMB`), expiring stale presses cleanly. Dodge (`Space`) still checks on press. | Being built: a press in the last **0.3 s** of an attack starts the next one, and holding the button repeats it ([combat pacing](12-combat-pacing.md)). Extend the buffer to dodge so an early tap never drops. |
| **Coyote time and jump buffering** | Stepping off a ledge or tapping jump just before landing stays forgiving during climbs. | Grounded `E` jump works while not dodging. | **100 ms coyote time** and **120 ms jump buffer** for reliable Relay Tower and ruin climbs. |
| **Shared slopes and stair collision** | Characters walk slopes, fords and ruin stairs smoothly without snagging or server-client drift. | The server and every client load the same ground and solids across the creek ford, relay stairs (`<= 32 cm` risers vs `45 cm` character step-up), plinth, aqueduct steps, Sunreach and the wider valley. Terrain slopes reach `~43°` against a `44.7°` climb limit ([traversal.md](../unreal/design/traversal.md), [valley.md](../unreal/design/valley.md)). The server builds machine navigation from the same solids in the first region and loads it ready-made beyond. | Live playtest checks for wading depth and stair feel. |
| **Dodge bursts, stamina and weapon kits** | Attacks carry readable windup, hit and recovery phases that stamina-gated dodges can cancel cleanly. | `Space` runs **0.38 s of root motion** inside **0.43 s of dodge state**, with **1.05 s local reuse**, **1.0 s server acceptance**, a `0.35 s` damage-evasion window, `25` stamina cost (`100` pool) and recovery-frame dodge canceling. `Config/Weapons.json` and `UCalyxCombatComponent` drive five weapons with four skills each, block and charge, a variable bow draw, and the fire, frost, shock and tear reactions. Four machines can be fought: Scrap-Hound, Fanear, Sower and Bellow-Bull. | Being built: each weapon's own pace, a shared one-second skill cooldown and slower movement while attacking or aiming ([combat pacing](12-combat-pacing.md)). Further machines follow the [roster](10-enemy-roster.md). |
| **Camera spring-arm and aim zoom** | Smooth shoulder follow that tightens for weakpoint shots without clipping walls. | `USpringArmComponent` (`378 cm` arm, `82°` FOV) eases to `235 cm` and `60°` FOV on bow `RMB` aim with `0.6×` aim sensitivity and mouse smoothing off, plus a dedicated loom fitting camera (`CalcCamera`). Server traces the crosshair against the `34 cm` Scrap-Hound jaw collider for weakpoint crits and a `3.20 s` break stagger ([encounter.md](../unreal/design/encounter.md)). | Tune wall-collision easing in tight ruins and evaluate subtle weakpoint aim magnetism if faster machines feel overly punishing under real latency. |
| **Hitstop, camera trauma and layered feedback** | Heavy strikes and part breaks combine visual impact, camera weight and sound. | Owner-scoped hit confirmation via `RecentImpacts()`, Scrap-Hound recoil and sparks, `CalyxBattleFx` skill/weakpoint shapes, jaw-break callouts, floating damage numbers and directional combat audio. A short camera lean follows heavy hits you land and hits you take (`CalyxImpactCamera`, strength squared), and **Reduce Camera Shake** turns it down. Boss ground warnings use the shared red and gold shapes (`HuntTelegraph`). | Add client-only **35 ms hitstop** on heavy hits and **55 ms** on weakpoint shatters, never pausing the server. |

**Telemetry check for foot skating** · Sample bone positions after pose evaluation (such as `TG_PostUpdateWork`) rather than `TG_PrePhysics`. Reading last frame's bones under this frame's actor transform creates false slide readings during acceleration and turns.

---

## 3. Desktop HUD, UX and accessibility

Calyx targets Windows desktop PCs with keyboard and mouse from `720p` through `1440p`. Keep the viewport open and avoid mobile-style oversized buttons or clutter.

### Implemented now

The desktop HUD (heads-up display) in `ACalyxHUD` and `HuntCombatHUD.inl` ([hud.md](../unreal/design/hud.md)) is designed to leave over 90% of the screen clear.

- **Framing and desktop controls** · In the Reach, a slim compass follows the camera while health and the tracked job share the upper left. The Foundry boss bar takes the centre, with a circular arena map to the right. Use `Tab` for the cursor, `H` for nameplates, `Home` to reset the trail and `C` for the character sheet. `Enter` opens chat with `/say` and `/party`. `M` opens the map, which covers the first region.
- **Combat sightline cues** · Camera-trace center reticle with bow draw arcs, an exact `34 cm` jaw **weakpoint highlight** matching the server collider, strictly owner-scoped hit confirmation (`RecentImpacts()`), directional incoming-damage and offscreen threat arcs (Hound lunge and training automaton pulse), world-space enemy HP/jaw/windup/status readouts and staggered floating damage numbers.
- **Accessibility settings** · Most keys can be changed. There are settings for mouse sensitivity, inverted look, reduced camera shake, interface size, nameplates, damage numbers and the combat log.
- **Legibility** · Use Ysabeau SC for titles and Fira Sans for instructions, measurements and key labels. Save gold for focus, sage for progress and cinnabar for health. The centre stays clear for aiming and attack warnings. Use the remaining edge space for skill and weapon silhouettes, cooldowns, party information and interaction prompts. Hold `F1` to review the controls.

### Planned for the 20-friend world

- **Teach by doing** · Skip walls of tutorial text. New Seekers arrive inside Sunreach's west gate. Lay out the first three minutes so the walk itself teaches moving, aiming at a weakpoint and dodging.
- **Progressive disclosure** · Keep the Level 1 screen quiet and reveal HUD elements as players gain their second weapon, first quest and first Mod Coil.
- **World signifiers and affordances** · Give gathering nodes, wrecks, NPCs and Relays subtle glints and contextual interaction prompts when approached.
- **Optimistic UI and clean transitions** · Play immediate local UI and sound response on equip, craft or potion use while the server confirms, and mask Forge-Vault transfers behind a clean blast-door fade.
- **More than color** · Use **distinct shapes and icons alongside colors** on elemental effects, weakpoints and telegraphs so color-blind players read every cue reliably.

---

## 4. Spatial audio, quieter footsteps and offline Gemini pipeline

Desktop audio should stay grounded, sparse and comfortable across a two-hour session with 20 friends in voice chat, avoiding loud drum-like thumps or constant audio clutter.

### Implemented now

The audio pass ([sound.md](../unreal/design/sound.md), [combat-audio.md](../unreal/design/combat-audio.md)) prepares 24 deterministic 48 kHz 16-bit PCM WAV files through `scripts/sound_prep.py`, imports them to `/Game/Hunt/Sound/*` via `scripts/sound_import.py` and drives playback from `UHuntSoundComponent`. All files derive from verified CC0 1.0 recordings tracked in the [sound credits](../unreal/assets/sound/CREDITS.md) (BigSoundBank, Kenney, AustralWaves and Freesound contributors OwlStorm and peridactyloptrix).

- **Quiet footsteps and surface routing** · High-passed outdoor short-grass recordings (`BigSoundBank #0854`) are paired with trail gravel (`BigSoundBank #3216`). Moving steps fire on foot-plant rising edges (`Speed2D >= 90`, `MoveWeight >= 0.32`) with a `0.24–0.30 s` cooldown, shuffle-bag non-repeat selection and `MaxCount = 2` concurrency, while landings use separate triggers and dodges suppress footsteps for `0.43 s` with a quiet cloth burst. Moving grass and trail baselines (`0.19–0.27` volume, `0.95–1.03` pitch, randomized `×0.94–1.06` volume and `×0.97–1.03` pitch) keep footsteps restrained. Surface detection uses `CurrentFloor` plus `ReachTrailWeight` (zero extra line traces) to distinguish **Creek**, **Workshop/Stone**, **Trail/Bank** and **Grass**, with optional auto-load hooks ready for `SW_StepStone`, `SW_StepWater` and `SW_LandWater` (falling back cleanly to pitch- and gain-shaped trail/grass waves until imported).
- **Combat, training and 3D machine mix** · Local weapon cues trigger once per authoritative `LastAttack.Serial` (preventing double bow releases), with tracked bow draw/full-draw settle/cancel let-down, distinct Spear combo/guard/skill framing and `ACalyxTrainingDummy` telegraph/pulse/hit/burn cues. Offline RMS calibration targets a quiet forest bed configured to duck during combat, with Scrap-Hound telegraphs, hits, jaw breaks and shutdowns mastered above footsteps. Spatial attenuation uses a **3.2 m inner radius plus 26 m falloff** with LPF from **5–26 m** ([Unreal Sound Attenuation](https://dev.epicgames.com/documentation/en-us/unreal-engine/sound-attenuation-in-unreal-engine)).
- **20-player crowd control and rejoin grace** · Dedicated servers skip audio. `UHuntSoundComponent` activates only on the locally controlled character, uses three concurrency pools (`Footstep` max 2, `LocalCombat` max 3, `Combat` max 4), skips remote footsteps/swaps, caps nearby remote weapon cues (`<= 12 m`) to one quiet spatial cue per `0.42 s` and applies a `0.35 s` possession-sync grace window on returning guests so rejoined state never bursts phantom cues.
- **Interactive auditioning** · Automated runs pass `-nosound`, so judge loudness, surface transitions and combat balance live in the interactive desktop client (`Play-Calyx.cmd` or `hunt.py play`).

### Planned runtime audio in Unreal

- **Dedicated stone, water and creek waves** · Import the CC0 (public domain) `step_stone`, `step_water`, `land_water` and `ambience_creek` recordings already in `apps/client/public/sfx/` via `sound_prep.py` and `sound_import.py`, then extend to Frostveil snow and Forge-Vault metal via `UPhysicalMaterial` queries while preserving the same quiet mastering target.
- **Living world emitters** · Position creek flow, Reedbinder servos, Veil Lynx clicks and distant Forge-Vault hum in 3D space, silencing any broken machine part immediately.
- **Adaptive biome crossfading** · Use MetaSounds to blend wind, birds and exploration stems into combat and boss layers on aggro, and into low sub-bass ambience underground.
- **Full-roster voice limiting** · Maintain pitch/volume variation and concurrency caps as more machines and bosses arrive.

### Planned offline Gemini API audio and 2D art pipeline

Keep the **$120 Gemini API allocation** strictly as a planned, unspent offline production budget — with a smaller planned slice for offline audio and the remainder available for offline 2D art. The Unreal desktop client never ships or reads a Gemini key. **Check current [Gemini API pricing](https://ai.google.dev/gemini-api/docs/pricing) before spending**, and audition every generated asset in-game before keeping it.

- **Adaptive soundtrack** · Plan one signature Sunreach leitmotif (acoustic strings and cello, subtle frontier percussion, airy sci-fi synth pads) and matched calm exploration, combat/boss and Forge-Vault stems using `lyria-3.5` (billed per song) or [Lyria 4](https://ai.google.dev/gemini-api/docs/models/lyria-4) (billed per request, including each editing turn) with audio conditioning and stem swapping.
- **Voiced NPCs, boss callouts and Old-World datapoints** · Plan directed dialogue for Sunreach's Forgemaster, Lodge Captain, Apothecary and Raiders, multi-speaker Old-World hologram logs in ruins and Cradle Bunker 09, and Corrupted Calyx AI announcements inside Forge-Vaults (*"INTRUSION DETECTED IN FABRICATION BAY — DEPLOYING WARDEN"*) using [Gemini 3.8 Flash TTS](https://ai.google.dev/gemini-api/docs/models/gemini-3.8-flash-tts), which bills audio output plus input across separate batch and standard tiers.
- **Short combat foley and licensing rules** · Keep bowstrings, weakpoint pings, dodge whooshes and footsteps sourced from recorded CC0 foley (BigSoundBank, Kenney or verified CC0 Freesound). Track source URL, original filename and license with every recording. The [Sonniss GDC library](https://sonniss.com/gameaudiogdc/) carries its own license and must be tracked separately if used.
- **Batch rules and remaining allocation** · Use [Gemini Batch](https://ai.google.dev/gemini-api/docs/batch-api) wherever a model supports it. [Gemini 3.8 Flash TTS](https://ai.google.dev/gemini-api/docs/models/gemini-3.8-flash-tts) supports batch requests, whereas [Lyria 4](https://ai.google.dev/gemini-api/docs/models/lyria-4) currently requires individual generation and edit requests, so confirm supported methods before submitting a set. Any unspent remainder of the $120 allocation can fund offline 2D art such as weapon, item and Mod Coil icons, skill icons, NPC portraits and biome loading murals.

---

## 5. Desktop performance, verification evidence and 20-player discipline

Our Windows desktop target is **60+ FPS (`< 16.6 ms` per frame)** at `1920 × 1080` across friends' PCs, including a 20-player boss encounter. Never trust average FPS alone. Track **startup time**, **`p99` frame duration** (99th-percentile single frame time in milliseconds), **`1% low` FPS** (average frame rate of the slowest 1% of frames) and **monotonic client tick intervals** so simulation-delta clamping cannot hide stalls.

### Implemented now

- **Bounded GPU configuration** · DX12 SM6 is configured for Software Lumen without hardware ray tracing, caps WPO foliage wind distance (`2000–4500 cm`), uses rigid shadow caching on pines and bushes (`EShadowCacheInvalidationBehavior::Rigid`), excludes meadow/water/distant ridges from Lumen's distance-field scene, uses Nanite on masonry/rock/land/workshop/heavy Scrap-Hound meshes, applies authored LODs and wind cutoffs to oaks and pines (with zero explicit HISM cull distance) and applies HISM cull distances to bushes and meadow plants. `CalyxBattleFx` caps per-character pooled pieces, limits unshadowed skill lights to six in the world and skips effects past `70 m`.
- **Lean headless simulation and caps** · Dedicated servers and `-nullrhi` clients skip rendering, audio, `BattleFx` and decorative foliage while sharing exact traversal and workshop solids. `IpNetDriver` sets a **configured server cap of 60 Hz** (`NetServerMaxTickRate=60`), `AScrapHound` caps net updates at `20 Hz` and derives windup/swipe progress locally, and `UHuntPlayerComponent` does not tick.
- **Graphics presets** · Low, Medium, High and Epic draw 50%, 58%, 67% and 100% of the screen's width and height and scale shadows, light, fog and foliage ([DefaultScalability.ini](../unreal/Calyx/Config/DefaultScalability.ini)). The first start uses High, with the frame rate capped three under the display's refresh rate.
- **Measured** · At 2560 × 1440 on the development PC, High runs at 181 frames a second in Sunreach and 183 on the western road, and Epic at 110 and 108. Method and limits are in the [performance note](../unreal/design/performance.md).
- **Test launcher frame caps** · By default `scripts/hunt.py` caps rendered views at **60 FPS** (at most **two rendered views**) and headless clients at **30 FPS**. Because a 60 FPS cap masks headroom, verify 60 FPS margin in a **separate rendered performance pass with a higher frame cap** and no screenshot capture.

### Not proven yet

Local results for multiplayer, saving and long sessions are in [platform and hosting](07-platform-and-hosting.md#evidence-so-far). Nothing yet measures 20 visible Seekers on one screen, a fight at full quality, a weaker PC or play over the internet. Automated runs are silent, so judge sound by ear.

### Planned performance work

- **Clear GPU trim order** · If the clearing exceeds 16.6 ms on a target desktop GPU, disable volumetric fog first, widen meadow `Cell` spacing or grass/mist draw distances second ([reach.md](../unreal/design/reach.md), [vista.md](../unreal/design/vista.md)) and protect landmarks, lighting readability and character silhouettes.
- **Shader warm-up** · Prepare shaders during loading in packaged builds so the first Fire Arrow, elemental shatter or boss slam does not hitch mid-fight.
- **Low and Medium** · Check how they look and run on an older PC. Distinct equipment shapes must stay readable even on Low.
- **Real hardware and hosted internet verification** · Measure packaged Windows builds on a weaker second PC and over real hosted internet latency with a live group before shipping new zones ([07-platform-and-hosting.md](07-platform-and-hosting.md)).

---

## 6. Intentional scope boundaries

Unreal gives us Lumen lighting, Virtual Shadow Maps and Nanite. We still skip features that burn desktop frame time, slow down authoring or hurt 20-player combat readability.

- **No mobile or touch targets.** Calyx is a Windows desktop PC game for keyboard and mouse.
- **No hardware ray tracing or path tracing.** Keep `r.Lumen.HardwareRayTracing` and `r.RayTracing` disabled so mid-range desktop GPUs can target 60 FPS.
- **No combat motion blur or heavy depth of field.** Motion blur stays off, and depth of field remains an optional non-combat choice so weakpoints, telegraphs and teammates stay sharp.
- **No dense garment cloth simulation, strand-based groom hair or facial lip-sync.** Use small controlled cloth layers and grouped hair, and inspect any simulated scarf against the collar and quiver before shipping it.
- **No full-body active ragdolls or mandatory heavy motion-matching databases.** Keep the shared skeleton and procedural stride, footing and torso-lead rig across 20 visible players, treating motion matching as an optional upgrade only if it wins head-to-head on feel and performance.
- **Streaming only when the regions fill up.** The whole valley loads at once today. World Partition, which streams the map in pieces, comes before the regions are furnished ([world plan](09-world-plan.md#how-we-get-there-in-unreal)). Dungeons are reserved spaces in the same world, not separate maps.
- **No runtime AI services or external asset servers.** All offline Gemini audio, 2D art and Tripo/Blender 3D work is baked into local Unreal assets before play.
