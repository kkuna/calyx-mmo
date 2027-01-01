# Calyx

In the Emerald Reach, a ruined aqueduct crosses a shallow creek and an enormous broken ring stands above the meadow. Wake the three smaller relays to bring the ring back to life.

**Part 1 is a single-player traversal playground for desktop browsers.** This build runs locally. It needs a keyboard, a mouse and a WebGL 2 browser. Multiplayer, combat, accounts and persistent characters are on the [build plan](docs/04-master-build-plan.md).

## Play locally

Use Node.js 22.13 or newer and npm. Run these commands from the `game` directory.

```sh
npm ci
npm run dev
```

Open [Calyx on localhost](http://127.0.0.1:5173/) or use the address Vite prints. Click **Explore** or press **Enter**. No accounts, API keys or external asset services are needed.

| Control | Action |
| --- | --- |
| Mouse or arrow keys | Look around |
| W A S D | Jog relative to the camera |
| Hold X / Shift | Walk / sprint |
| E | Jump |
| Space | Roll in the direction of movement, or forward from rest |
| C | Try on equipment at the weaver’s loom |
| H | Toggle the HUD for an unobstructed view |
| Tab or Esc | Release the mouse and clear movement |
| Click or Enter | Return to play |

Each section on the stamina bar pays for one dodge. Steer toward the gold compass diamond and approach a cyan relay. It turns amber when it wakes. You can visit the meadow, creek bend and high terrace in any order. The crossing with stepping stones leads to the stairs below the ring.

Two detours are worth taking on the way to the ring.

- **Creek bank** · Turn left after the first relay. The Reedbinder winds wire through the reeds. Walk close enough for it to notice you, then step back and watch it return to work.
- **Weaver’s workshop** · Take the eastern path and go up the steps. Press **C** by the loom to try on the reed crown and spool guards separately or together. Press **V** to cycle through **Outfit**, **Face** and **Arms**. Use **A/D** or the left and right arrow keys to turn. **Wear** keeps your selection for this run. **Cancel** or **Esc** restores the previous outfit. These pieces are cosmetic.

After waking the ring, keep exploring or open **Settings → Reset Trail** to return to the overlook. Reloading starts a fresh run. Your browser remembers graphics quality, audio, sensitivity and inverted look. If the browser blocks mouse capture, drag to look or use the arrow keys.

## Verify the build

```sh
npm test
npm run check:world
npm run build
npm run preview
```

The production preview normally opens at [127.0.0.1:4173](http://127.0.0.1:4173/). Building checks TypeScript, the download budget and the absence of the test-only state reader. The Node traversal check walks, jogs and sprints across the same collision map used in the browser.

For browser checks, install the Playwright browsers once, then run the tests or the frame-time sample.

```sh
npx playwright install --no-shell chromium firefox
npm run test:browser
npm run benchmark
```

The browser suite uses an isolated test build on port 5198. It moves the character with keyboard and mouse events. Set `PLAYWRIGHT_CHANNEL=chrome` to use locally installed Chrome for the Chromium project.

The benchmark runs the production build at 1920 × 1080 and measures 12 seconds of jogging and rotating the camera after warmup. It prints average FPS, the slowest 1% of frames, median and 99th-percentile frame times. Results depend on the computer, browser and display refresh rate. To select a browser and preset, run e.g. `npm run benchmark -- chrome high` or `npm run benchmark -- firefox low`.

## Code and assets

- [Client](apps/client/src/main.ts) starts the Three.js scene and React HUD. The game loop renders interpolated poses, advances physics at 60 Hz and samples HUD changes separately.
- [Shared simulation](packages/shared/src/index.ts) defines terrain, solid obstacles, Rapier movement and relay discovery. The server workspace currently contains a [headless route check](apps/server/src/check-world.ts).
- The [workshop](art/waystation/README.md) is built in Blender. Its roof, posts and stairs share their dimensions with the simulation. The valley, vegetation, ruins and Reedbinder are built in code.
- The [Blender fitting guide](art/fit/README.md) shows the Seeker by equipment slot. Run `node --import tsx art/fit/build.ts` to recreate it from the current game. Open `.artifacts/fit/fit.blend`, hide **Rig**, **Mounts** and **Guides** in the Outliner for a clear view, and toggle **Outfit → scarf** to check the fit. Save edits in a separate file. The guide uses simplified colors and static cloth.
- The [locomotion tools](art/locomotion/README.md) retarget 15 motion captures to the Seeker and adapt the fastest gait for sprinting. The data used in this project was obtained from [mocap.cs.cmu.edu](https://mocap.cs.cmu.edu/). The database was created with funding from NSF EIA-0196217.
- [Asset credits](apps/client/public/CREDITS.md) cover models, motion, fonts and [the bundled recordings](apps/client/public/sfx/CREDITS.md).
