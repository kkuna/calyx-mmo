# Agent & Orchestration Guidelines

## Project Overview
**Calyx** is a third-person desktop action MMORPG for up to 20 friends. The world kept moving, with or without us. Follow [the visual direction](docs/01-vision-world-and-zones.md#5-visual-direction) for grounded characters, layered equipment and natural landscapes. Use efficient geometry and preserve material detail, atmosphere and silhouettes at the gameplay camera distance.

**Desktop only.** Build for Windows desktop and laptop players with keyboard and mouse. Keep keyboard navigation and desktop accessibility. Skip mobile layouts, touch controls, phone emulation and mobile QA. Pass this scope to every delegate.

The primary project is [Calyx in Unreal Engine 5.9](unreal/Calyx/Calyx.uproject). Start with the [migration handoff](docs/08-unreal-migration.md) and [local build instructions](unreal/README.md). Three.js under `apps/` and `packages/` is paused as a visual, behavior and balance reference. The original local Unreal comparison is archived. Keep changes in the primary project unless specifically asked to change a reference.

Read the relevant planning documents in `docs/` before implementing a subsystem.
- `docs/01-vision-world-and-zones.md` — World bible, biomes, hub upgrades, dungeons, machine bestiary, art direction
- `docs/02-gameplay-systems.md` — Third-person camera and desktop controls, 5 weapon-driven roles (`Q`-swap), weakpoints, elemental reactions, quests, professions, economy
- `docs/03-technical-architecture.md` — Unreal C++ world authority, gameplay ownership, content, equipment, proposed persistence and delivery
- `docs/04-master-build-plan.md` — 14 playable parts with desktop checks
- `docs/05-craft-visuals-and-game-feel.md` — Mandatory lighting, game-feel, UX, audio, performance standards, and Gemini API offline asset pipeline

## Multi-Model Parallel Execution & Routing Policy
- **Main Driver:** **GPT-6.3 Astra** (`providerInstanceId: "codex"`, `model: "gpt-6.3-astra"`) drives orchestration, integration, and core architecture coordination.
- **Priorities:** Keep the current milestone in focus. Answer questions directly and collect suggestions for review at a natural checkpoint. Leave ideas marked “for later” on the backlog until their planned part. Route implementation to the specialists below and use the main thread to review their work, integrate it and verify the result in game.
- **3D Work (Unreal Engine, materials, lighting, camera rig, procedural/low-poly 3D models, animations, VFX, telegraphs, terrain, water, foliage):** Delegate to **Claude Opus 5.6 (High)** (`providerInstanceId: "claudeAgent"`, `model: "claude-opus-5-6"`, `options: { "effort": "high" }`).
- **Gameplay and quests** can also go to **Claude Opus 5.6 (High)**. Use Claude for these workstreams when Neon is at its limit. Include the connected HUD, game data, replication and saves in the same division of work.
- **Other workstreams** such as navigation, audio and icon batch scripts, tests and reviews normally go to **Gemini Neon (High)** (`providerInstanceId: "antigravity"`, `model: "gemini-4-neon"`, `options: { "thought_level": "high" }`).
- **Default to parallelism:** Whenever a build part splits into independent workstreams, fan them out in parallel across the routed models above with strict file-ownership boundaries so execution stays fast and non-blocking.
- **Avoid bottlenecks:** Favor autonomous end-to-end execution of each planned part (implement → build → verify the changed behavior → commit cleanly) and only pause to ask the user when a major creative or irreversible decision is needed.

## Asset sourcing
- **Reuse first.** Check existing Calyx assets and [free Fab options](art/README.md#free-fab-assets) when a feature needs sounds, animation, models, materials, effects, environments, procedural generation, sample projects or Unreal tools. Choose the smallest useful piece. Verify its source, price, license and fit with the current Windows build. Keep marketplace source packs out of Git. Use a separate project for evaluation, especially for plugins and code.
- **Choose by medium.** Audition sounds at the current mix level. Retarget motion against the Seeker and preserve server timing. For a missing or distinctive 3D model, use the Tripo workflow below. Keep asset generation and external tools out of the running game.

## 3D assets
- **Tripo generates an original design. Claude prepares it for Unreal.** Assign each new design to one Claude Opus 5.6 High agent. This includes standalone weapons and wearable gear. Use game-resolution mesh and texture settings by default. Prioritize a clear silhouette and good fit in motion. Reuse the same mesh for wear, dye, ornament and material variants.
- **One complete model per Tripo generation.** Send the whole design in one job with the full silhouette in view. Claude checks proportions, repairs geometry and materials, fits the rig in Blender, separates wearables and breakable parts, builds collision and LODs, and checks the result at gameplay distance. Do not submit separate generation jobs for individual body parts, armor plates, accessories or components of the same design. The first Seeker portrait was an earlier experiment.
- After inspecting a model, record its useful proportions, material choices, joint placements, cleanup decisions and reusable techniques under `art/`. Turn repeated work into local tools and pass the notes to future delegates.
- Use the [Tripo Studio skill](https://github.com/Tripo-Developer/Tripo-Studio-MCP) and the Studio MCP server at `https://msapi.tripo3d.ai/mcp`. Verify the connection with a read-only list call in each provider before submitting a job. Sign in with OAuth outside the game. Never store credentials, signed download links or private references in Git.
- The project's Studio subscription has a stated 12,000-credit allowance. Check the estimated cost first. Assign each asset to one agent and use a stable idempotency key for that request. Check outstanding tasks before retrying. The [Tripo CLI uses a separate API balance](https://www.tripo3d.ai/help/api-plugins/tripo-studiotripo-api).
- Use original Calyx concepts for generation. Check the exported mesh from all sides in Blender. Fix scale, topology, materials, skin weights and fits there, then ship only the optimized local asset. Keep source notes and reproducible processing steps under `art/`. See [the asset pipeline](docs/03-technical-architecture.md#3d-asset-pipeline).

## Offline Asset Generation (Gemini API)
- `GEMINI_API_KEY` lives in `.env` (strictly gitignored — never print, log, or commit secrets).
- Keep the roughly $120 Gemini API balance untouched. Do not submit API jobs or opt into paid overages. The following offline asset options are on hold until the user authorizes credit use.
  - **Music & adaptive stems:** `lyria-4` / `lyria-3.5` (`v1beta`)
  - **Voiced NPCs, Vault AI & Old-World Datapoints:** `Gemini 3.8 Flash TTS`
  - **2D UI art / icons / portraits:** Gemini image generation models
- **Always prefer the Gemini Batch API** for bulk asset generation when the model supports it. Use individual requests for short trials and models without batch support. See the [audio plan](docs/05-craft-visuals-and-game-feel.md) for model capabilities and the local sound libraries.

## Engineering Rules
- Build the Unreal project with one integration owner. Run imports, launches and gameplay checks serially through the local scripts. Use a matching source build for a packaged dedicated server. Exclude engine binaries, caches, credentials and private source downloads from Git.
- **Make progress visible.** Prioritize a playable Windows build and a short route the player can try. Use a build and a focused check for the change at hand. Reuse existing evidence. Save full multiplayer reruns and long simulations for major shared-world changes, a specific regression or an explicit request.
- Keep simulation and collision available to a headless server. Keep presentation and sound on rendered clients. Avoid per-frame allocations and per-frame network events. Check shared claims, late joins and the 20-person encounter when they are affected.
- Always bake `docs/05-craft-visuals-and-game-feel.md` craft standards (exposure, indirect lighting, contact shadows, 180 ms input buffering, coyote time, hitstop, trauma screen shake, shader precompilation) into each part as it is built.
- Every economic/item mutation (loot pickup, P2P trade, Guild Vault, crafting, town upgrades) must execute inside an immediate SQLite ACID transaction (`BEGIN IMMEDIATE`) and write to `audit_log`.
