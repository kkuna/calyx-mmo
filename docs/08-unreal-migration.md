# 08 — Moving Calyx to Unreal

**Decision** · Build Calyx for desktop in [Unreal Engine 5.9](../unreal/Calyx/Calyx.uproject). Keep the [Three.js build](../README.md#threejs-reference) playable as a reference. The goal is still one living world where all 20 friends can meet and fight together.

## What the move costs us

We have playable examples from the first three parts of a [14-part plan](04-master-build-plan.md). Those parts established movement, a social world and training combat. They also concentrated much of the engine-specific work. The local Unreal hunt already supplies foundations for those areas and a working enemy. The Three.js prototype had no production accounts, persistent characters, quest saves or inventory records to transfer. Unreal now keeps local Seeker saves.

The first pass restored the valley route, social play and training combat. The main risk has shifted to keeping a busy shared fight responsive across different PCs. Each milestone has a playable test.

## What carries over

| Keep | Adapt for Unreal |
| --- | --- |
| [World and art direction](01-vision-world-and-zones.md) | A late-summer valley, sunlit stones and a creek framed by layers of grass, colored flowers, dark trees and distant ridges. Keep the broken ring legible from spawn. |
| [Seeker and combat rules](02-gameplay-systems.md) | Preserve personal faces, hair, markings, layered cloth, salvaged details and visible gear. Use Unreal lighting and grounded motion. Keep the two-weapon swap and the meaning of each ability. |
| [Story draft](06-story-and-quests-draft.md) | Give players a simple shared reason to care about the road and machines from level 1 to 20. Let friends join late. The raid stays optional. The story remains a proposal. |
| [Craft guide](05-craft-visuals-and-game-feel.md) | Check the gameplay camera, directional changes, landing, foot contact, material response and audio priorities. Preserve recordings and original art tools. |
| [Private world for 20](07-platform-and-hosting.md) | Use Unreal server authority, movement prediction and replication. Preserve identity, contribution credit and reconnect rules. Keep the hosted login service separate from world saves. |

## First playable milestones

| Area | What is playable and what remains |
| --- | --- |
| A desktop game | [Play Standalone](../Play-Standalone.cmd) runs the staged Windows client on this PC. [Play Together](../Play-Together.cmd) connects two clients to a separate local development server. Two packaged clients reached character selection together in an offscreen test. The [solo preview](../unreal/scripts/check_package.py) also requires the selector and released cursor. These startup checks leave the real save database closed. See [setup and controls](../unreal/README.md) for a fresh checkout. |
| A shared place | The creek, crossing, relay terrace and workshop use shared collision. The connected route covered 29 waypoints, including both loom pieces and all three beacons. Look for the Reedbinder working at the water. |
| Friends | Change your name, join a chat group, mute another guest and return to the same outfit and hunt after a short drop. The local server reserves your place for 12 seconds. See the [20-person test and its limits](07-platform-and-hosting.md#evidence-so-far). |
| Combat | Saved Seekers can equip any two of five weapons at Sunreach. Guests keep the spear and bow. A [four-player and a five-player hunt](07-platform-and-hosting.md#mixed-weapon-groups) verified the separate combat roles. The Scrap-Hound, Fanear and Sower have breakable parts and individual loot. |
| Shared encounter | Take the [terrace passage](../unreal/README.md#through-the-ring-to-redrock-foundry) to the Alpha Bellow-Bull. A third guest joined a fight after a valve broke, shared a gold ring, revived a teammate and earned personal salvage through the rescue. A [20-connection local run](../unreal/README.md#local-twenty-player-check) reached full boss scaling. All 20 players dealt damage and collected three salvage each. The desktop client still needs a matching standalone dedicated server and a second PC test before hosting. |
| Durable progress | Local profiles save the character, outfit, equipment, loot, five mastery tracks and a safe checkpoint. A [two-weapon save](../unreal/scripts/check_armory.py) retained its progress during the upgrade and kept a separate copy of the old database. A backup restore and an orderly exit during play preserved the new position and one copy of the hunt rewards. Temporary guest loot expires with the world. Hosted accounts and quest progress are separate work. |
| Desktop controls | Esc opens the menu. A local input test verified a saved binding after reload, chat isolation and click to resume after focus loss. A [15-minute offscreen run](07-platform-and-hosting.md#evidence-so-far) completed 97 cycles with reduced graphics and simulated display changes. Full-quality performance, physical monitor switching, live Alt+Tab and audible sound still need a desktop session. |

## What changed in the first view

The early trial used a different clearing, a tighter camera and one mostly undifferentiated outfit. Changing renderer alone would leave those differences intact. The migration uses the original ring and pennant geometry, brighter layers of grass and flowers, the existing articulated Seeker rig, a dyed shoulder drape and a wider exploration camera. Facial features, hair and cloth now vary across Seekers. Guest Seekers can fit a crown and guards at the workshop. Saved Seekers can change their appearance at Sunreach and keep it with their equipment across restarts.

The [technical plan](03-technical-architecture.md) records implementation and ownership. The [build plan](04-master-build-plan.md) sets the order and playable checks. The local trial's measurements are evidence for the decision, with their original limits preserved in the [hosting notes](07-platform-and-hosting.md).
