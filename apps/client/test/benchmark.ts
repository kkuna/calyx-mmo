import { fileURLToPath } from 'node:url'
import { chromium, firefox, type Browser } from '@playwright/test'
import { preview } from 'vite'

// Run without video capture, DevTools or a second context competing for the GPU.
const [engine, quality = 'medium'] = process.argv.slice(2)
if ((engine && !['chrome', 'chromium', 'firefox'].includes(engine)) ||
    !['low', 'medium', 'high'].includes(quality)) {
  throw new Error('Usage: npm run benchmark -- [chrome|chromium|firefox] [low|medium|high]')
}
const server = await preview({
  root: fileURLToPath(new URL('..', import.meta.url)),
  preview: { host: '127.0.0.1', port: 5199, open: false },
})
const url = server.resolvedUrls!.local[0]

async function run(browser: Browser, name: string) {
  const page = await browser.newPage({ viewport: { width: 1920, height: 1080 } })
  const errors: string[] = []
  page.on('pageerror', error => errors.push(error.message))
  page.on('console', msg => { if (msg.type() === 'error') errors.push(msg.text()) })
  await page.addInitScript(preset => {
    localStorage.setItem('calyx.preferences.v1', JSON.stringify({ quality: preset }))
  }, quality)
  await page.goto(url)
  const start = page.getByRole('button', { name: 'Click to begin playing' })
  await start.waitFor()
  const info = await page.evaluate(() => {
    const gl = document.querySelector('canvas')!.getContext('webgl2')!
    const debug = gl.getExtension('WEBGL_debug_renderer_info')
    return {
      gpu: gl.getParameter(debug ? debug.UNMASKED_RENDERER_WEBGL : gl.RENDERER),
      ready: Math.round(performance.now()),
    }
  })
  await start.click()
  await page.keyboard.down('w')
  // Move down the trail, then circle near the creek. Exclude initial shader and audio warmup.
  await page.waitForTimeout(2100)
  await page.keyboard.down('ArrowLeft')
  await page.waitForTimeout(3000)
  const stats = await page.evaluate(async () => {
    const deltas: number[] = []
    let previous = 0
    const elapsed = await new Promise<number>(resolve => {
      let start = 0
      const frame = (now: number) => {
        if (previous) deltas.push(now - previous)
        else start = now
        previous = now
        if (now - start < 12_000) requestAnimationFrame(frame)
        else resolve(now - start)
      }
      requestAnimationFrame(frame)
    })
    deltas.sort((a, b) => a - b)
    const percentile = (p: number) => deltas[Math.ceil(deltas.length * p) - 1].toFixed(2)
    const slowest = deltas.slice(-Math.ceil(deltas.length * 0.01))
    return {
      fps: (1000 * deltas.length / elapsed).toFixed(1),
      low: (1000 * slowest.length / slowest.reduce((a, b) => a + b, 0)).toFixed(1),
      p50: percentile(0.5), p99: percentile(0.99),
      frames: deltas.length, hitches: deltas.filter(t => t >= 50).length,
    }
  })
  await page.keyboard.up('ArrowLeft')
  await page.keyboard.up('w')
  if (errors.length) throw new Error(errors.join('\n'))
  console.log(`\n${name} ${browser.version()} | ${quality} | 1920×1080 | ${info.gpu}`)
  console.log(`Ready in ${info.ready} ms. ${stats.frames} frames, ${stats.fps} FPS average, ${stats.low} FPS 1% low.`)
  console.log(`Frame times p50 ${stats.p50} ms, p99 ${stats.p99} ms. ${stats.hitches} frames at or above 50 ms.`)
}

try {
  for (const name of (engine ? [engine] : ['chromium', 'firefox'])) {
    const browser = name === 'firefox'
      ? await firefox.launch({ firefoxUserPrefs: { 'webgl.force-enabled': true } })
      : await chromium.launch({ channel: name, args: ['--enable-gpu'] })
    try {
      await run(browser, name)
    } finally {
      await browser.close()
    }
  }
} finally {
  await server.close()
}
