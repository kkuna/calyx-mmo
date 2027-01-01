# Calyx

**Calyx is a third-person action game for up to 20 friends, made in Unreal Engine 5.9 for Windows.** Explore the Emerald Reach, restore the old relays and hunt machines together. Break a Scrap-Hound’s jaw spring to shorten its reach, claim your share of the wreck and take it to Nell’s forge in Sunreach.

[Play standalone on this PC](Play-Standalone.cmd) · [Try two local windows](Play-Together.cmd) · [Development build](Play-Calyx.cmd) · [Setup and controls](unreal/README.md)

[Documents](docs/README.md) · [To-do list](docs/TODO.md) · [14-part plan](docs/04-master-build-plan.md) · [World plan](docs/09-world-plan.md) · [One world for 20 friends](docs/07-platform-and-hosting.md)

## What you can do today

- **Make a Seeker and keep it.** Twenty save slots on the PC that runs the world. Your level, gear and jobs are saved.
- **Fight four machines with five weapons.** Scrap-Hound, Fanear, Sower and the Bellow-Bull. Each has parts to break. Each weapon is a role: tank, bruiser, archer, caster or healer.
- **Earn gear that differs.** Drops come in four qualities with rolled bonus stats, and better gear looks better on the character. Nell tempers, retunes and makes pieces to order.
- **Work for the town.** Jobs from Nell and the Lodge, and a town board where everyone gives toward a shared project.
- **Walk the whole valley.** It is 1.4 km across. The Emerald Reach is built. The other three regions are bare ground with roads.

The [to-do list](docs/TODO.md) says what is being built now and what is next.

## Where things are

| Folder | What is in it |
| --- | --- |
| [unreal](unreal/README.md) | The game: the Unreal project in `unreal/Calyx`, build and check scripts in `unreal/scripts`, and a design note for each piece in `unreal/design` |
| [docs](docs/README.md) | The world, the rules of play, the plans and the to-do list |
| [art](art/README.md) | How models are made and imported, and the list of art each contributor fetches |
| [apps](apps/README.md), `packages`, `tests` | The first, browser version of the game. Paused and kept as a reference |

## Working on Calyx

Start with the [rules](AGENTS.md), the [to-do list](docs/TODO.md) for what is done and in progress, and the [Unreal setup](unreal/README.md) to build and run.

### Art that is not in this repository

Models and textures from Fab are licensed to the account that claimed them, so they stay out of Git. The game builds and plays without them and shows its own plainer stand-ins. To see the world as intended:

1. Sign in to [Fab](https://www.fab.com) with your own Epic account. Add each listing in the [local art list](art/README.md#art-that-is-not-in-git) to your library on its free tier. Never pay for a tier.
2. Download the files to the folder that list names.
3. Run the import script that list names.

Never commit the downloads or the imported assets. `unreal/cache` and `unreal/Calyx/Content/Hunt/LocalFab` are ignored for that reason.

### If you add something, write it down

Do it in the same commit as the change. The next person only knows what is written.

| You added or changed | Record it in |
| --- | --- |
| A Fab listing or any other outside art, sound or tool | The [local art list](art/README.md#art-that-is-not-in-git): listing, creator, license, date, what you changed and how to import it |
| A model made with Tripo or Blender | A note under [art](art/README.md) |
| How something in the game behaves, or a balance number | Its design note under `unreal/design`, or the numbered document in `docs` |
| A script, a check, or how to build and run | The [Unreal setup](unreal/README.md) |
| A plugin, program or account others will need | The [Unreal setup](unreal/README.md), and here if the game will not build without it |
| A decision | "Decided" in the [to-do list](docs/TODO.md), with the date and who made it |
| Work started, finished or dropped | The [to-do list](docs/TODO.md) |

### Background research

The [early research](docs/research/README.md) on engines, networking, economies and hosting is kept under `docs/research/background`. It is a general survey written before the engine was chosen. Read it for ideas and sources. The numbered documents in `docs` hold the decisions.
