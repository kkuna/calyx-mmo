import { defineConfig } from '@playwright/test'

const baseURL = 'http://127.0.0.1:5198'
const worldPort = 5291
const worldURL = `ws://127.0.0.1:${worldPort}`

export default defineConfig({
  testDir: './tests/multiplayer',
  testMatch: /.*\.pw\.ts/,
  outputDir: './test-results/multiplayer',
  timeout: 120_000,
  expect: { timeout: 15_000 },
  // Run browser projects and multiplayer tests sequentially so multi-page WebGL stays steady.
  workers: 1,
  reporter: 'list',
  use: {
    baseURL,
    viewport: { width: 1440, height: 900 },
    screenshot: 'only-on-failure',
    trace: 'retain-on-failure',
  },
  projects: [
    { name: 'chromium', use: {
      browserName: 'chromium',
      channel: process.env.PLAYWRIGHT_CHANNEL || 'chromium',
      launchOptions: { args: ['--enable-gpu'] },
    } },
    { name: 'firefox', use: {
      browserName: 'firefox',
      launchOptions: { firefoxUserPrefs: { 'webgl.force-enabled': true } },
    } },
  ],
  webServer: [
    {
      name: 'world',
      command: 'npm run dev:server',
      port: worldPort,
      env: { PORT: String(worldPort) },
      timeout: 30_000,
    },
    {
      name: 'client',
      command: 'npm run serve:test -w @calyx/client',
      url: baseURL,
      env: { VITE_WORLD_URL: worldURL },
      timeout: 60_000,
    },
  ],
})
