# 08 — Where the move to Unreal stands

**The move is done.** Calyx is built in [Unreal Engine 5.9](../unreal/Calyx/Calyx.uproject) with C++, and all new work goes there. It began as a browser game. That build is [paused and kept as a reference](../README.md#threejs-reference) for looks and behaviour. The Unreal game does not need it to run, and nothing new is added to it.

**What came across.** The valley route, guest play and chat, the spear and bow, the training target and the sound recordings came first. Many models began as the browser build's shapes, and the [design notes](../unreal/design/) say so where it matters for rebuilding one. Saved characters, loot, jobs, crafting, the town, the other three weapons, most machines and the wider valley exist only in Unreal.

**What the move still leaves open.**

- A packaged server. Two players connect through an editor process today.
- A second, weaker PC, and play over a real network.
- Signing in with an account.

These belong to Parts 5 and 6 of the [build plan](04-master-build-plan.md), and the [to-do list](TODO.md) tracks them.

| To find out | Read |
| --- | --- |
| How to build, play and check the game | [Unreal setup](../unreal/README.md) |
| How the code and the save are organised | [Technical architecture](03-technical-architecture.md) |
| What has been tested with 20 players, and the limits | [Platform and hosting](07-platform-and-hosting.md#evidence-so-far) |
