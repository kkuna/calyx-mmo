# Research

Notes that inform Calyx. The numbered documents in [docs/](../) hold the current decisions.

## About Calyx

- [Loot, shards and salvage](economy-and-loot.md): what shards should buy and the gaps found in the loot design. Several of its proposals have since been built, so check the [to-do list](../TODO.md).
- [Performance](performance.md): what costs graphics time in the Reach and what to test. Measured results are in the [performance design note](../../unreal/design/performance.md).

## Background

These nine documents are a general survey of how large online games are built. They were written on 31 December 2026, before the engine was chosen, so read them for ideas and sources and not as the Calyx plan. Each one opens with a short note on how it applies to the game.

- [System architecture](background/01-system-architecture.md): server authority, splitting a world across servers, saving and recovery.
- [Engines and tech stacks](background/02-engines-and-tech-stacks.md): engines, server languages and backend services compared.
- [Networking and multiplayer](background/03-networking-and-multiplayer.md): protocols, bandwidth sums, hiding delay and deciding what each player is sent.
- [Gameplay loops and fun](background/04-gameplay-loops-and-fun.md): what keeps players coming back, combat styles and ways to progress.
- [Open-source projects](background/05-open-source-mmorpgs-reference.md): repositories worth reading, with their licence warnings.
- [Economies and trading](background/06-virtual-economies-and-trading.md): money sources and sinks, markets and trades that cannot duplicate items.
- [Security, anti-cheat and botting](background/07-security-anticheat-and-botting.md): threats, server checks and how bots are caught.
- [Running a live game](background/08-liveops-tooling-and-content-scale.md): content tools, moderation, testing with bots and keeping a world busy.
- [Costs, hosting and roadmap](background/09-economics-hosting-and-indie-roadmap.md): hosting prices, business models and why small projects fail.
