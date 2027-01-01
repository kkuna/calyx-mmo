# Calyx

**Calyx is a desktop action MMORPG in Unreal Engine 5.9.** Explore Emerald Reach, restore the old relays and hunt three kinds of machine with friends. Break the Scrap-Hound’s jaw spring, dodge its lunge and claim a wearable mantle.

[Play standalone on this PC](Play-Standalone.cmd) · [Try two local windows](Play-Together.cmd) · [Development build](Play-Calyx.cmd) · [Setup and controls](unreal/README.md)

[Unreal project](unreal/Calyx/Calyx.uproject) · [Migration status](docs/08-unreal-migration.md) · [14-part plan](docs/04-master-build-plan.md) · [One world for 20 friends](docs/07-platform-and-hosting.md)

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

## Three.js reference

The previous browser build stays playable. It supplies the original landscape, character, social and combat reference for Unreal. The instructions below describe that browser version.

In the Emerald Reach, a ruined aqueduct crosses a shallow creek and an enormous broken ring stands above the meadow. Wake the three smaller relays to bring the ring back to life.

**Parts 1 and 2 are playable in Chrome and Firefox.** Open the clearing solo or explore it with local guests. You can see each other sprint, dodge and change outfits at the loom. Use a desktop browser with WebGL 2, a keyboard and a mouse. Combat, accounts, saved equipment, fullscreen and quests are on the [build plan](docs/04-master-build-plan.md).

## Play locally

Use Node.js 22.13 or newer and npm. Run these commands from the `game` directory.

```sh
npm ci
npm run dev
```

Open [Calyx on localhost](http://127.0.0.1:5173/) or use the address Vite prints. Click **Explore** or press **Enter**. The plain URL stays offline solo and skips loading multiplayer modules. No accounts, API keys, or external asset services are needed.

### Play with local guests

Run the local world server in one terminal and the Vite client in a second terminal from the `game` directory.

```sh
npm run dev:server
```

```sh
npm run dev
```

The world server binds to `127.0.0.1` on port `2567` by default (`PORT` overrides the server port, and `VITE_WORLD_URL` overrides the client WebSocket endpoint from `ws://127.0.0.1:2567`). Open three desktop tabs to test movement, parties, and chat together.

```text
http://127.0.0.1:5173/?guest=Alice&party=Reach
http://127.0.0.1:5173/?guest=Bram&party=Reach
http://127.0.0.1:5173/?guest=Cora
```

You can also open the plain URL and click **Join friends** in the top-right corner to enter a guest name and optional party tag on the same origin. In development and test builds, append `&lag=100` to simulate round-trip latency in milliseconds (capped at 2000 ms RTT and split evenly across inbound and outbound gameplay traffic). Production builds ignore `lag`.

### Controls

| Control | Action |
| --- | --- |
| Mouse or arrow keys | Look around |
| W A S D | Jog relative to the camera |
| Hold X / Shift | Walk / sprint |
| E | Jump |
| Space | Roll in the direction of movement, or forward from rest |
| C | Try on equipment at the weaver’s loom |
| H | Toggle the HUD and remote nameplates for an unobstructed view |
| Enter | Begin or resume play when the cursor is free, or open and send chat during active guest play |
| Tab or Esc | Release the mouse and clear movement (Esc also closes chat, settings, the player list, or a loom fitting) |
| Click | Return to play |

Each section on the stamina bar pays for one dodge. Steer toward the gold compass diamond and approach a cyan relay. It turns amber when it wakes. You can visit the meadow, creek bend, and high terrace in any order. The crossing with stepping stones leads to the stairs below the ring.

Two detours are worth taking on the way to the ring.

- **Creek bank** · Turn left after the first relay. The Reedbinder winds wire through the reeds. Walk close enough for it to notice you, then step back and watch it return to work.
- **Weaver’s workshop** · Take the eastern path and go up the steps. Press **C** by the loom to try on the reed crown and spool guards separately or together. Press **V** to cycle through **Outfit**, **Face**, and **Arms**. Use **A/D** or the left and right arrow keys to turn. **Wear** keeps your selection for this run, and in guest mode the server checks that you stand near the loom before sharing the worn pieces with other tabs. **Cancel** or **Esc** restores the previous outfit. Previews stay local, and both pieces remain cosmetic.

After waking the ring, keep exploring or open **Settings → Reset Trail** to return to the overlook. In guest mode, resetting asks the server to return you to your spawn slot with the default outfit. Reloading starts a fresh run. Your browser remembers graphics quality, audio, sensitivity, and inverted look. If the browser blocks mouse capture, drag to look or use the arrow keys.

### Multiplayer scope and limitations

- **Network rates** · Local movement predicts at 60 Hz using the shared Rapier controller and sends batches of 3 input frames per world tick. The Colyseus 0.16 server simulates and broadcasts state patches at 20 Hz (50 ms ticks), validates finite movement inputs and sequence order, and sends private reconciliation checkpoints each tick. Small local corrections smooth out over subsequent frames, while large jumps, resets, and rejoins snap cleanly. Remote Seekers interpolate roughly 100 ms behind received snapshots and clamp at the latest state.
- **Room and reconnect** · One localhost `world` room holds up to 20 guests across spaced spawn slots near the overlook. On a brief drop, the server marks the guest away and reserves their identity, position, and worn loom gear for 12 seconds while the client retries its reconnection token automatically. If the window expires, click **Reconnect** in the top-right status badge to join fresh. Leaving cleanly or timing out removes the character with no leftover duplicate.
- **Session-only identity and permissions** · Each tab receives a fresh opaque server session ID distinct from its displayed guest name. Guest and party names allow 1 to 20 plain single-line characters, and duplicate guest names receive a numeric suffix from the server. No accounts, cookies, or database writes exist yet. The **Players** button in the top-right HUD lists current Seekers and provides per-player chat mute stored only for that tab session by session ID.
- **Chat and party semantics** · Press **Enter** during active guest play to open the chat composer, and press **Esc** to close it. `/say` reaches every online guest in the room, and `/party` reaches only online guests sharing the same non-empty case-insensitive `&party=` tag. Typing `/say` or `/party` alone switches the active channel, and the channel button toggles it as well. Messages allow up to 200 single-line plain characters, limit each guest to 5 messages per 4 seconds, and keep the newest 60 lines visible. Party tags scope `/party` chat only, with invites, party frames, and shared progression scheduled for later parts.
- **Local vs synced world state** · Player positions, movement animations, nameplates, deterministic per-session cloth dyes, chat, and confirmed loom outfits replicate across tabs. Relay beacon discovery, the Reedbinder’s reactions, and browser settings remain local to each tab, and remote Seekers emit no audio. Combat is planned for Part 3.

## Verify the build

The Part 2 checks passed in desktop Chrome and Firefox. The three-guest test covers sprinting, rolling, nameplates, room and party chat, muting, leaving and rejoining under 100 ms simulated round-trip latency. The [server timing tests](apps/server/test/cadence.test.ts) also exercise coarse Windows timers. Run the two browser suites separately because they use the same test port.

Run unit, server, traversal, and bundle checks from the `game` directory.

```sh
npm test
npm run test:server
npm run check:world
npm run build
npm run preview
```

`npm test` covers the shared simulation and client modules. `npm run test:server` verifies the Colyseus `WorldRoom` authority, chat, party isolation, reconnects, and loom checks. `npm run check:world` walks, jogs, and sprints across the shared collision map in Node. `npm run build` checks TypeScript, GLB integrity, the 500 kB application chunk and 10 MB gzip download budgets, and the absence of the test-only state reader. The production preview normally opens at [127.0.0.1:4173](http://127.0.0.1:4173/).

For browser checks, install the Playwright browsers once, then run the solo suite, the multiplayer suite, or the frame-time sample.

```sh
npx playwright install --no-shell chromium firefox
npm run test:browser
npm run test:multiplayer
npm run benchmark
```

`npm run test:browser` runs the solo clearing suite against an isolated test build on port `5198`. `npm run test:multiplayer` starts the world server with `PORT=5291` and the test client with `VITE_WORLD_URL=ws://127.0.0.1:5291` on port `5198`, then runs three guests across Chromium and Firefox under 100 ms simulated lag. Set `PLAYWRIGHT_CHANNEL=chrome` to use locally installed Chrome for the Chromium project.

The benchmark runs the production build at 1920 × 1080 and measures 12 seconds of jogging and rotating the camera after warmup. It prints average FPS, the slowest 1% of frames, median, and 99th-percentile frame times. Results depend on the computer, browser, and display refresh rate. To select a browser and preset, run `npm run benchmark -- chrome high` or `npm run benchmark -- firefox low`.

On the development PC with a Radeon RX 7900 XTX at 1920 × 1080 and Medium quality, the Part 2 solo run averaged 164.0 FPS in Chrome 159 and 158.7 FPS in Firefox 162. The slowest 1% averaged 100.8 and 78.5 FPS respectively. These numbers cover one active game window. The three-tab run checks gameplay separately.

## Code and assets

- [Client](apps/client/src/main.ts) starts the Three.js scene and React HUD. The game loop renders interpolated poses, advances local physics at 60 Hz, samples HUD changes at 20 Hz, and loads [the guest session](apps/client/src/net/session.ts) and [remote Seekers](apps/client/src/entities/Guests.ts) lazily when `?guest=` is present.
- [Shared simulation](packages/shared/src/index.ts) defines terrain, solid obstacles, Rapier movement, relay discovery, and [the multiplayer protocol](packages/shared/src/protocol.ts).
- [World server](apps/server/src/index.ts) runs the localhost Colyseus 0.16 [world room](apps/server/src/rooms/WorldRoom.ts) alongside the [headless route check](apps/server/src/check-world.ts).
- The [workshop](art/waystation/README.md) is built in Blender. Its roof, posts, and stairs share their dimensions with the simulation. The valley, vegetation, ruins, and Reedbinder are built in code.
- The [Blender fitting guide](art/fit/README.md) shows the Seeker by equipment slot. Run `node --import tsx art/fit/build.ts` to recreate it from the current game. Open `.artifacts/fit/fit.blend`, hide **Rig**, **Mounts**, and **Guides** in the Outliner for a clear view, and toggle **Outfit → scarf** to check the fit. Save edits in a separate file. The guide uses simplified colors and static cloth.
- The [locomotion tools](art/locomotion/README.md) retarget 15 motion captures to the Seeker and adapt the fastest gait for sprinting. The data used in this project was obtained from [mocap.cs.cmu.edu](https://mocap.cs.cmu.edu/). The database was created with funding from NSF EIA-0196217.
- [Asset credits](apps/client/public/CREDITS.md) cover models, motion, fonts, and [the bundled recordings](apps/client/public/sfx/CREDITS.md).
