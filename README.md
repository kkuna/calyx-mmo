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
| W A S D | Move relative to the camera |
| Shift | Sprint |
| E | Jump |
| Space | Roll in the direction of movement, or forward from rest |
| H | Toggle the HUD for an unobstructed view |
| Tab or Esc | Release the mouse and clear movement |
| Click or Enter | Return to play |

Each section on the stamina bar pays for one dodge. Steer toward the gold compass diamond and approach a cyan relay. It turns amber when it wakes. You can visit the meadow, creek bend and high terrace in any order. The crossing with stepping stones leads to the stairs below the ring.

After waking the ring, keep exploring or open **Settings → Reset Trail** to return to the overlook. Reloading starts a fresh run. Your browser remembers graphics quality, audio, sensitivity and inverted look. If the browser blocks mouse capture, drag to look or use the arrow keys.

## Verify the build

```sh
npm test
npm run check:world
npm run build
npm run preview
```

The production preview normally opens at [127.0.0.1:4173](http://127.0.0.1:4173/). Building checks TypeScript, the download budget and the absence of the test-only state reader. The Node traversal check walks and sprints the same collision map used in the browser.

For browser checks, install the Playwright browsers once, then run the tests or the frame-time sample.

```sh
npx playwright install --no-shell chromium firefox
npm run test:browser
npm run benchmark
```

The browser suite uses an isolated test build on port 5198. It moves the character with keyboard and mouse events. Set `PLAYWRIGHT_CHANNEL=chrome` to use locally installed Chrome for the Chromium project.

The benchmark runs the production build at 1920 × 1080 and measures 12 seconds of walking and rotating the camera after warmup. It prints average FPS, the slowest 1% of frames, median and 99th-percentile frame times. Results depend on the computer, browser and display refresh rate. To select a browser and preset, run e.g. `npm run benchmark -- chrome high` or `npm run benchmark -- firefox low`.

## Code and assets

- [Client](apps/client/src/main.ts) starts the Three.js scene and React HUD. The game loop renders interpolated poses, advances physics at 60 Hz and samples HUD changes separately.
- [Shared simulation](packages/shared/src/index.ts) defines terrain, solid obstacles, Rapier movement and relay discovery. The server workspace currently contains a [headless route check](apps/server/src/check-world.ts).
- The terrain, vegetation, props, character, animation and visual effects are built in code. [Sound credits](apps/client/public/sfx/CREDITS.md) list the bundled recordings. [Cinzel](apps/client/public/licenses/cinzel.txt) and [Plus Jakarta Sans](apps/client/public/licenses/plus-jakarta-sans.txt) ship with their font licenses.
