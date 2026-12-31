# Agent & Orchestration Guidelines

## Project Overview
**Calyx** — a third-person stylized low-poly browser Action MMORPG ("WoW-lite" for ≤20 friends) inspired by *Horizon Zero Dawn* ("the world kept moving, with or without us").

Read the master planning docs in `docs/` before implementing any subsystem:
- `docs/01-vision-world-and-zones.md` — World bible, biomes, hub upgrades, dungeons, machine bestiary, art direction
- `docs/02-gameplay-systems.md` — Third-person pointer-lock controls, 5 weapon-driven roles (`Q`-swap), weakpoints, elemental reactions, quests, professions, economy
- `docs/03-technical-architecture.md` — TypeScript monorepo (`shared`/`client`/`server`/`content`), Vanilla Three.js + React/Tailwind/Zustand HUD, shared Rapier3D WASM, Colyseus 0.16, Recast navmesh, SQLite WAL + Drizzle, Discord OAuth2
- `docs/04-master-build-plan.md` — 14 independently playable build parts with concrete browser exit gates
- `docs/05-craft-visuals-and-game-feel.md` — Mandatory lighting, game-feel, UX, audio, performance standards, and Gemini API offline asset pipeline

## Multi-Model Parallel Execution Preference
- **Available model families:** We have access to **Gemini**, **Codex**, and **Claude** models (discover exact provider/model IDs via `orchestrator_capabilities` before delegating).
- **Default to parallelism:** Whenever a build part or task splits into independent workstreams (e.g., `packages/shared` schemas & math vs. `apps/client` Three.js rendering/HUD vs. `apps/server` Colyseus/Rapier/DB vs. offline asset pipelines vs. independent code/craft reviews), delegate them **in parallel** across subagents/delegates with clear file ownership boundaries so execution stays fast and non-blocking.
- **Avoid bottlenecks:** Favor autonomous end-to-end execution of each planned part (implement → typecheck/test → verify browser exit gate → commit cleanly) and only pause to ask the user when a major creative or irreversible decision is needed.

## Offline Asset Generation (Gemini API)
- `GEMINI_API_KEY` lives in `.env` (strictly gitignored — never print, log, or commit secrets).
- Budget: ~$120 in Gemini API credits reserved for offline build-time generation:
  - **Music & adaptive stems:** `lyria-4` / `lyria-3.5` (`v1beta`)
  - **Voiced NPCs, Vault AI & Old-World Datapoints:** `Gemini 3.8 Flash TTS`
  - **2D UI art / icons / portraits:** Gemini image generation models
- **Always prefer the Gemini Batch API** for bulk asset generation (higher rate limits + ~50% lower cost); use synchronous calls only for quick single-asset tests or interactive multi-turn `lyria-4` stem edits.

## Engineering Rules
- Never put React inside Three.js `requestAnimationFrame`; keep render/physics loops allocation-free.
- Always bake `docs/05-craft-visuals-and-game-feel.md` craft standards (`AgX`/`ACES` tone mapping, IBL, contact shadows, 180 ms input buffering, coyote time, hitstop, trauma screen shake, shader precompilation) into each part as it is built.
- Every economic/item mutation (loot pickup, P2P trade, Guild Vault, crafting, town upgrades) must execute inside an immediate SQLite ACID transaction (`BEGIN IMMEDIATE`) and write to `audit_log`.
