# 05 — Game Dev Craft, Visuals, Audio & Game-Feel Spec

> **Inspiration:** *"Learn new words — you can only ask for what you can imagine."*  
> This doc translates industry game-dev vocabulary into **plain English** AND maps every high-impact technique directly onto our **Three.js (WebGL2) + Rapier3D + Colyseus** browser stack — separating **must-have browser craft** from AAA traps we intentionally skip.

---

## 1. Visuals, lighting and atmosphere

### Visual review

Compare the same views at the same resolution before and after an art change. Use the [reference observations](01-vision-world-and-zones.md#5-visual-direction) to judge the result. Keep screenshots from the running browser with the normal game camera. A close-up can help find a defect, but players should see the improvement during movement.

1. **Overlook** · With the HUD hidden, can a new player see where to walk, read the Seeker against the grass and find the broken ring through the trees? Check the separation between the path, the near woods, the valley and distant ridges.
2. **Orbit** · Turn the camera around the stationary character. Look for believable posture, a readable face, hair and equipment that clear each other, weight on both feet and distinct responses to light from woven cloth, metal and leather.
3. **Creek and stairs** · Sprint, roll, jump and stop beside a rock. Check contact shadows, reflection direction, ripples and foot planting. Watch for shimmering leaves, obvious repeated textures or shapes, and distant detail appearing abruptly.
4. **Terrace** · Check the lit ring from both sides and look back along the route. The amber signal should survive a bright sky without bleaching the surrounding stone. Recheck the view with the HUD enabled at a laptop resolution.
5. **Performance** · Run the browser suite and frame-time sample in the [run guide](../README.md#verify-the-build). Check load time, slow frames, visual stability and the transfer budget together. Compare results on the same hardware.

### WebGL 2 techniques

| **Term** | **Plain-English Meaning** | **How We Implement It in Calyx (Three.js)** |
| :--- | :--- | :--- |
| **Linear Color Space & Tone Mapping (`ACES` / `AgX`)** | Converts bright HDR light values cleanly to monitor colors so sunlight and glowing cores never blow out into ugly neon chalk. | Enable `renderer.toneMapping = THREE.AgX` (or `ACESFilmic`) + `SRGBColorSpace` from **Part 1**. |
| **IBL (Image-Based Lighting) & Hemisphere Fill** | Real shadows aren't pitch black — the blue sky and green grass bounce soft fill light into dark sides. | Procedural sky `PMREMGenerator` environment map + `HemisphereLight` (sky blue top / warm earth bottom) + directional golden sun. |
| **Rim Light / Fresnel** | A subtle bright edge glow along silhouettes that separates characters and machines cleanly from the background. | Stylized Fresnel rim term on character/machine materials so silhouettes pop in grass and dim Forge-Vaults. |
| **Cascaded Shadow Maps (CSM) + Soft Shadows (`PCF`)** | High-res crisp shadows near the player, lower-res shadows far away, with soft edges and no floating "peter-panning" or striping ("shadow acne"). | `three-csm` (2–3 cascades) + tuned `shadowBias` / `normalBias` + cheap dark **contact/capsule shadow** blobs under feet & machines so nothing looks floating. |
| **Ambient Occlusion (`SSAO` / `GTAO` / Baked AO)** | Soft darkening where surfaces meet (wall corners, under arches, machine joints) that gives 3D geometry instant weight. | Bake AO into `.glb` vertex colors / low-res textures (nearly free!) + optional toggleable GTAO pass for higher-end GPUs. |
| **Exponential Height Fog & Aerial Perspective** | Distant mountains/ruins gently fade into warm sunlit haze (low fog in valleys, clear air on peaks), making a 1.2 km valley feel gigantic. | Custom height-fog shader injection synced to each biome's palette (warm golden mist in Emerald Reach → dusty amber in Redrock → crisp blue in Frostveil). |
| **Color Grading & Time-of-Day Cycle** | Subtle movie-like color shifts per biome and across sunrise / noon / golden hour / starry twilight. | Server-synced 45-minute day/night cycle driving sun angle, Kelvin warmth, fog color, sky dome, and turning on Sunreach lanterns & glowing machine eyes at dusk! |
| **Selective Bloom** | Makes *only* glowing machine weakpoints, plasma edges, fire arrows, and AoE telegraphs softly radiate light without blurring the HUD or grass. | Emissive values > `1.0` with high bloom threshold (`UnrealBloomPass` / `postprocessing` `BloomEffect`). |
| **Vertex Wind & Instanced Foliage** | Grass blades and pine branches sway smoothly in rolling wind gusts on the GPU with almost zero CPU cost. | `InstancedMesh` grass & trees + simple sine/noise vertex shader displacement driven by global `uTime` & wind direction. |
| **Terrain Slope/Height Blending & Decals** | Automatically paints grass on flat ground, rock on steep cliffs, snow on peaks (preventing stretched textures), plus blast/scorch marks on the floor. | Custom 3-layer terrain splat/triplanar shader + pooled **Decal** projections for Blaze explosions and boss ground slams. |
| **Depth-Based Water & Shoreline Foam** | Rivers and flooded ruins look translucent at shallow edges, deep turquoise in the middle, with soft white foam along banks. | Lightweight stylized water shader sampling depth/shore distance + scrolling normal ripples. |
| **Weenies (Horizon Landmarks) & Silhouette Readability** | Giant memorable silhouettes on the horizon that pull your eye naturally so you navigate by sight instead of staring at the minimap. | Tilted Old-World dish (Sunreach), glowing Relay Towers, frozen giant Titan husk (Frostveil Ridge), and the vertical Signal beam (Crater). |

---

## 2. Game Feel & "Juice" (Why Pressing Buttons Feels Addictive)

This is the single biggest secret in game dev: **responsiveness is mostly micro-timings measured in 30–200 milliseconds.** Every item below is lightweight TypeScript code with massive payoff:

| Term | Plain-English Meaning | Exact Spec for Calyx |
| :--- | :--- | :--- |
| **Input Buffering** | If you press Dodge or Attack 0.15s *before* your current swing ends, the game remembers and triggers it on the very first legal frame instead of ignoring you. | **180 ms input buffer** for attacks, abilities, weapon swap, and dodge roll. |
| **Coyote Time & Jump Buffering** | Lets you jump for ~100 ms after stepping off a ledge (and press jump 120 ms before landing) so Relay Tower climbs never feel unfairly clumsy. | **100 ms coyote time** + **120 ms jump buffer** in shared movement controller. |
| **Step-Up / Slope Handling** | Characters glide smoothly up small stairs, roots, and ruin curbs instead of snagging on a 15 cm edge. | Rapier `KinematicCharacterController` auto-step (`0.4 m`) + slide-along-wall + `45°` max climb slope. |
| **Acceleration & Deceleration Curves** | Snappy start/stop momentum with subtle body lean into turns — avoids both sluggish ice-skating and robotic instant-stop snapping. | Tuned ground acceleration/friction curves in `packages/shared/math/`. |
| **Anticipation → Active → Follow-Through & Animation Canceling** | Every attack has a readable windup (*anticipation*), snappy hit frame (*active*), and recovery (*follow-through*) that you can **dodge-cancel** out of so combat feels razor-sharp. | Data-driven tick phases per attack in `content/weapons.json`; dodge roll cancels recovery frames cleanly. |
| **Hitstop & Impact Frames** | A tiny 30–60 ms freeze on your character/camera (plus a bright flash frame) when a heavy melee strike or weakpoint crit connects — gives hits unmistakable *weight/heft*. | Client-only **35 ms hitstop** on heavy hits, **55 ms** on weakpoint shatter / part break (never pauses server tick!). |
| **Trauma-Based Screen Shake** | Smooth, decaying camera shake scaled by squared `trauma` (`shake = trauma²`) and distance from the explosion. | Micro-bump on sword hits; big directional rumble when a Blaze Canister explodes or boss slams nearby. |
| **Camera Damping, Look-Ahead & Aim Zoom** | Camera smoothly trails movement with subtle FOV pull-in when holding RMB to draw your bow, plus smooth Rapier wall-collision spring-arm. | Damped spring follow + smooth `FOV 62° → 45°` zoom on RMB bow aim + subtle weakpoint **aim magnetism** (generous hit sphere). |
| **Feedback Layering ("Juice")** | Every meaningful action hits **3 senses at once**: visual spark/arc + physical hitstop/shake + crisp sound. | Weakpoint hit = gold crit pop + directional spark burst + 45 ms hitstop + metallic *PING!* SFX. |

---

## 3. UX, Onboarding & Accessibility (Zero Confusion for Your 20 Friends)

- **FTUE (First-Time User Experience) & "Teach by Doing":** Skip walls of tutorial text. Spawn new characters at Sunreach's overlook facing a glowing Relay and a Training Dummy — a 3-minute starter quest naturally walks them through Move → Aim Weakpoint → Dodge → Blaze Canister Blast.
- **Progressive Disclosure:** Don't dump 50 icons on screen at Level 1. Unlock/reveal HUD elements cleanly as players get their second weapon, first quest, and first Mod Coil.
- **Signifiers & Affordances:** Interactive objects (gathering nodes, wrecks, NPCs, Relays) emit subtle visual glints and show clean contextual `[E] Salvage Power Core` prompts when approached.
- **Optimistic UI & Loading Masking:** Clicking equip, craft, or potion plays immediate crisp UI/sound feedback while the server confirms; entering a Forge-Vault dungeon uses a smooth glowing blast-door fade transition so asset/room handoff feels seamless.
- **Accessibility Basics:** Remappable keybinds, mouse sensitivity slider, screen-shake toggle (motion comfort), and **distinct shapes + icons alongside colors** on elemental effects & telegraphs (color-blind friendly!).

---

## 4. Spatial Audio, Voiced World & Gemini API Audio Pipeline

**Part 1** uses [30 local recordings](../apps/client/public/sfx/CREDITS.md) from BigSoundBank, Kenney, rubberduck, AustralWaves and Freesound contributors (OwlStorm and peridactyloptrix). Foot contacts in the animation trigger the matching ground, trail or water sample and visual effect. The creek grows louder near the bank and shifts in stereo with the camera, and Web Audio positions the Reedbinder’s lift, spool, latch and bearing sounds at the machine. Web Audio also layers wind, jump and roll sounds, and the relay signal. Start audio on a play gesture and suspend it when the cursor is released. The browser never needs the Gemini key.

Reserve the Gemini budget for offline assets, especially original music and directed voices. Audition each new sound in the game, including quiet exploration and repeated actions. Check the pitch variation, timing and how well the sound carries above wind and music.

### 4.1 Offline Gemini API Audio Production Strategy (~$15–$25 of $120 Budget)
- **Adaptive *Horizon*-Style Soundtrack (`lyria-4` / `lyria-3.5` on `v1beta`, ~$0.06–$0.10/track):**
  - Generate one signature **Sunreach Leitmotif** (warm acoustic strings/cello, subtle tribal percussion, airy sci-fi synth pads), then use `lyria-4` **audio conditioning & stem swapping** to produce perfectly matched **Calm Exploration** and **Combat / Boss** layers per biome (Emerald Reach, Redrock Ruins, Frostveil Ridge, Signal Crater) plus eerie sub-bass synth scores for **Forge-Vaults** & **Cradle Bunker 09**.
- **Fully Voiced NPCs, Boss Callouts & Old-World Datapoints (`Gemini 3.8 Flash TTS`, ~$0.81–$1.60/hr of audio):**
  - Distinct, line-by-line directed voices for Sunreach's Forgemaster, Lodge Captain, Apothecary, and Raiders.
  - **Signature *Horizon* Moment:** Voiced **Old-World Hologram Audio Logs** hidden in ruins and Cradle Bunker 09 (multi-speaker scientists/engineers from 300 years ago!), plus cold, echoing **Corrupted Calyx AI announcements** inside Forge-Vaults (*"INTRUSION DETECTED IN FABRICATION BAY — DEPLOYING WARDEN"*).
- **Crisp Combat Foley & Short SFX (Best Tool for the Job):**
  - For bowstrings, impacts and footsteps, layer short recorded sounds with Web Audio. Prefer Kenney or explicitly CC0 files on Freesound. Keep the source, original file name and license with every recording. The [Sonniss GDC library](https://sonniss.com/gameaudiogdc/) has its own license and must be tracked separately.
- **Bonus Use of Remaining Credits:** The leftover ~$95 of the $120 budget can also fund **high-craft 2D game art** (consistent stylized weapon/item/Mod Coil icons, skill icons, NPC portraits, and biome loading murals) via offline scripts!
- **Bulk generation** should use [Gemini Batch](https://ai.google.dev/gemini-api/docs/batch-api) wherever the selected model supports it. [Gemini 3.8 Flash TTS](https://ai.google.dev/gemini-api/docs/models/gemini-3.8-flash-tts) supports batch requests for spoken dialogue and audio logs. [Lyria 4](https://ai.google.dev/gemini-api/docs/models/lyria-4) currently requires individual generation and edit requests. Check the model's supported methods before submitting a new asset set.

### 4.2 Runtime Web Audio Craft
- **Spatial 3D audio** · A player should hear the whirr of a Reedbinder's spool by the bank, the click of a Veil Lynx behind their left shoulder or the hum of a distant Forge-Vault. A broken part falls silent.
- **Randomized Pitch & Volume Variation (`±8%`):** Every sword swing, arrow twang, and footstep slightly varies pitch/volume so it never sounds like a repetitive robotic loop.
- **Footstep Surface Detection:** Distinct soft crunch on grass, tap on stone ruins, crunch on Frostveil snow, and metallic clang inside Forge-Vaults.
- **Ambient Soundscapes & Adaptive Crossfading:** Wind/birds/river ambience above ground → low sub-bass synth hum inside vaults; calm exploration tracks smoothly crossfade into combat/boss stems on aggro.
- **Voice Limiting & Audio LOD:** Cap simultaneous identical sounds so a 20-player raid volley stays punchy instead of clipping speakers.

---

## 5. Browser Performance Discipline (Smooth 60+ FPS on Every Friend's Laptop)

- **Frame Budget (`<16.6 ms` for 60 FPS) & `p99` Frame Pacing:** Track 1% lows, not just average FPS, so boss fights never hitch.
- **Allocation-Free Render Loops:** Reuse module-level scratch `THREE.Vector3`, `Quaternion`, and `Matrix4` pools inside the render & physics loops — eliminates JavaScript garbage-collection stutter spikes!
- **Instancing, Batching & LODs:** Batch all grass/trees/rocks via `InstancedMesh`, simplify distant meshes (`LOD` / distance culling), and compress `.glb` assets with `gltf-transform` (Meshopt/Draco) + shared palette atlases.
- **Shader Precompilation (`renderer.compileAsync`):** Warm up combat VFX/telegraph shaders during initial load so the *first* Fire Arrow or Boss Slam never causes a 200 ms shader-compile freeze!
- **Graphics Quality Preset Toggle (Low / Medium / High):** Lets a friend on an older MacBook turn off GTAO/bloom/grass density and still hold a rock-solid 60 FPS.

---

## 6. Intentional Scope Boundaries (What We Skip on Purpose)

These terms from AAA Unreal/DX12 game-dev lists are **intentionally skipped** in our browser Three.js stack because they cost huge complexity or aren't viable in WebGL2:
- ❌ Hardware Ray Tracing / Path Tracing / RTGI / DDGI / ReSTIR
- ❌ Nanite-style Virtual Geometry / Mesh Shaders
- ❌ DLSS / FSR / Frame Generation
- ❌ Dense garment simulation, individual hair strands and full facial lip-sync. Use small cloth meshes, grouped hair and controlled secondary motion.
- ❌ Motion matching and full-body active ragdolls. Use a shared skeleton with blended movement, aim and reaction animations.
- ❌ World Partition / Streaming Clusters *(our whole 1.2 km compact valley loads cleanly with simple distance culling + instanced dungeons!)*
