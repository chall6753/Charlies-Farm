import { expect, test, type Page } from '@playwright/test'
import { resolve } from 'node:path'

// Exercise the actual public bundle with simulated time and local files.
// Requests never reach a Cloudflare Worker or a live farm server.
async function spectator(page: Page, ageSeconds = 0, tent?: unknown) {
  const calls = { snapshots: 0, history: 0 }
  const start = new Date('2026-12-01T12:00:00Z')
  await page.clock.install({ time: start })
  await page.route('https://spectator.test/**', async route => {
    const path = new URL(route.request().url()).pathname
    if (path === '/api/spectator/history') {
      calls.history++
      return route.fulfill({ json: [] })
    }
    if (path === '/api/spectator') {
      calls.snapshots++
      return route.fulfill({
        headers: { Date: start.toUTCString() },
        json: { mode: 'live', status: 'current', readings: { ph: 6.1 }, crops: [{Oakleaf:2},{},{Bibb:1}], tent,
          updatedAt: new Date(start.getTime() - ageSeconds * 1000).toISOString() },
      })
    }
    const file = path === '/' ? 'index.html' : path.slice(1)
    if (!['index.html','spectator.css','spectator.js','chart-scale.mjs','favicon.svg','plant-factory.jpg'].includes(file)) {
      return route.abort()
    }
    return route.fulfill({ path: resolve('../backend/cmd/spectator/site', file) })
  })
  await page.goto('https://spectator.test/')
  await expect(page.locator('#data-mode')).toHaveText('Live readings')
  return calls
}

async function visibility(page: Page, hidden: boolean) {
  await page.evaluate(value => {
    Object.defineProperty(document, 'hidden', {configurable: true, value})
    document.dispatchEvent(new Event('visibilitychange'))
  }, hidden)
}

test('public readings poll once a minute, defer chart reads and stop while hidden', async ({page}) => {
  const calls = await spectator(page)
  await expect(page.locator('#crop-rows')).toContainText('Oakleaf × 2')
  expect(calls).toEqual({snapshots: 1, history: 0})
  await page.locator('#overview-readings .reading').first().click()
  await expect.poll(() => calls.history).toBe(1)
  await page.clock.fastForward(50000)
  expect(calls.snapshots).toBe(1)
  await page.clock.fastForward(11000)
  await expect.poll(() => calls.snapshots).toBe(2)
  await visibility(page, true)
  await page.clock.fastForward(360000)
  expect(calls).toEqual({snapshots: 2, history: 1})
  await visibility(page, false)
  await expect.poll(() => ({...calls})).toEqual({snapshots: 3, history: 2})
})

test('public readings expire locally before the next request', async ({page}) => {
  const calls = await spectator(page, 60, [[null],[null],[{variety:'Bibb',ageDays:1,harvest:'2027-01-03'}]])
  const ph = page.locator('#overview-readings [data-sensor="pH"] .value')
  await expect(ph).toContainText('6.1')
  await page.clock.fastForward(31000)
  await expect(page.locator('#data-mode')).toHaveText('Readings delayed')
  await expect(page.locator('#growing')).toBeHidden()
  await expect(page.locator('#crop-jump')).toBeHidden()
  await expect(ph).not.toContainText('6.1')
  expect(calls.snapshots).toBe(1)
})

test('read-only tent keeps empty gaps and switches crops without another request', async ({page}) => {
  const tent = [
    [null,null,null,null,null], [null,null,null,null,null,null],
    [{variety:'Oakleaf', ageDays:20, harvest:'2026-12-26'},null,null,
      {variety:'Bibb', ageDays:1, harvest:'2027-01-03'},null],
  ]
  const apiCalls:string[] = []
  page.on('request', request => {
    if (request.url().includes('/api/')) apiCalls.push(request.method() + ' ' + new URL(request.url()).pathname)
  })
  const calls = await spectator(page, 15, tent)
  const map = page.locator('#crop-map')
  await expect(page.locator('#crop-count')).toHaveText('2 of 16 planted')
  await expect(map.locator('.crop-slot')).toHaveCount(16)
  await expect(map.getByRole('button')).toHaveCount(2)
  await expect(map.getByRole('img',{name:'Row 3 · Slot 2 · Empty'})).toBeVisible()
  await expect(page.locator('#crop-age')).toHaveText('20 days')
  await expect(page.locator('#crop-harvest')).toHaveText('Dec 26, 2026')
  for (const width of [1280, 768, 360, 320]) {
    await page.setViewportSize({width, height:860})
    expect(await map.evaluate(el => el.scrollWidth <= el.clientWidth)).toBe(true)
  }
  const bibb = map.getByRole('button', {name:'Row 3 · Slot 4 · Bibb'})
  await bibb.click()
  await expect(page.locator('#crop-variety')).toHaveText('Bibb')
  await expect(page.locator('#crop-age')).toHaveText('1 day')
  await expect(page.locator('#crop-harvest')).toHaveText('Jan 3, 2027')
  expect(apiCalls).toEqual(['GET /api/spectator'])
  await page.clock.fastForward(61000)
  await expect.poll(() => calls.snapshots).toBe(2)
  await expect(bibb).toHaveAttribute('aria-pressed','true')
  await expect(map.locator('input,textarea,form')).toHaveCount(0)
})
