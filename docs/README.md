# Documents

Calyx is a third-person action game for up to 20 friends, made in Unreal Engine 5.9 with C++ for Windows. This page says what to read first and how far to trust each document.

## Start here

1. **[Main readme](../README.md)**: what the game is, what is in the repository, and what each contributor has to fetch for themselves.
2. **[Unreal setup](../unreal/README.md)**: get it running, play it, and find the check for what you change.
3. **[AGENTS.md](../AGENTS.md)**: how people and their agents share this repository. Read it before your first commit.
4. **[Where the move to Unreal stands](08-unreal-migration.md)**: one page on what is done and what is still open.
5. **[To-do list](TODO.md)**: what is being worked on, what is decided and what is free to pick up.

Then read the documents for the part you will work on.

## Which document wins

The code and its data files say what the game does today. The to-do list and the current rules say what it should do. If an older document disagrees with either, it is wrong: fix it in the same change.

| Standing | Meaning |
| --- | --- |
| **Current** | Describes the game as it is, or rules that are decided |
| **Plan** | Agreed direction for work that is mostly still ahead |
| **Draft** | A proposal. Don't build from it without asking |
| **Background** | Ideas and sources, not decisions |

## The numbered documents

| Document | What it is for | Standing |
| --- | --- | --- |
| [01 World bible](01-vision-world-and-zones.md) | The setting, the four regions, every machine's idea and the visual direction | Plan |
| [02 Gameplay systems](02-gameplay-systems.md) | Controls, weapons, loot, crafting, the town, jobs and defeat | Current. Parts still to build are marked |
| [03 Technical architecture](03-technical-architecture.md) | Where things live in the code, who decides what, the save file and the art pipeline | Current. Hosting is a plan |
| [04 Build plan](04-master-build-plan.md) | Fourteen playable parts, each with a check at the end | Plan |
| [05 Craft and game feel](05-craft-visuals-and-game-feel.md) | The quality bar for light, motion, interface, sound and speed | Current. Built and planned are separate |
| [06 Story and quests](06-story-and-quests-draft.md) | The story from level 1 to 20 | Draft |
| [07 Platform and hosting](07-platform-and-hosting.md) | What has been tested with many players, hosting costs and what comes before a private play night | Current, with dated test records |
| [08 The move to Unreal](08-unreal-migration.md) | What the move finished and what it left open | Current |
| [09 The whole valley](09-world-plan.md) | The map, distances and the stages to build it | Plan, decided |
| [10 Enemy roster](10-enemy-roster.md) | Which machine stands where, and the order to build them | Plan. Three choices are still open |
| [11 Levels and experience](11-levels-and-experience.md) | Fighting above your level, the 30 hours to level 20 and sharing in a party | Current rules, being built |
| [12 Combat pacing](12-combat-pacing.md) | How fast each weapon attacks and how long a fight lasts | Current rules, being built |
| [13 The Old World and what is left of it](13-old-world-and-what-is-left.md) | What the ruined modern world looks like, what fits it and what gets rebuilt | Plan, decided. Work starts next iteration |
| [To-do list](TODO.md) | Progress through the build plan, and every decision with its date | Current |

## Elsewhere in the repository

| Place | What it is for | Standing |
| --- | --- | --- |
| [Unreal setup](../unreal/README.md) | Setup, controls, packaging and every local check | Current |
| [Design notes](../unreal/design/) | One note for each piece of the game: how it works, its measurements and how to rebuild it | Current for the piece it names |
| [Art guide](../art/README.md) | Making models, free assets, and art that is not in Git | Current |
| [Research](research/README.md) | Studies for Calyx, and a general survey of large online games | Background |
| [Browser build](../apps/README.md) | The first version of the game, under `apps/`, `packages/` and `tests/` | Paused. A reference for looks and behaviour |

## When you change something

Update the document that describes it in the same commit. Run `python unreal/scripts/check_links.py` after moving a file or renaming a heading.
