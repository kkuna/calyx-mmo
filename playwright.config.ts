import { defineConfig } from '@playwright/test'

const baseURL = 'http://127.0.0.1:5198'

export default defineConfig({
  testDir: './tests',
  timeout: 65_000,
  expect: { timeout: 15_000 },
  // One foreground WebGL context at a time, so RAF throttling cannot skew the tests.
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
  webServer: {
    // Use a separate test build, so a source edit cannot reload a run mid-jump.
    command: 'npm run serve:test -w @calyx/client',
    url: baseURL,
    timeout: 30_000,
  },
})
