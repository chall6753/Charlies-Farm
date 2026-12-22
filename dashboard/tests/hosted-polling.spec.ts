import { test, expect, type Page } from '@playwright/test'

// Serve the built admin UI on a fake HTTPS origin. Only static files come
// from the loopback simulator. All controller responses and writes are fake.
async function hosted(page: Page, view: string) {
  const calls: string[] = []
  let signedIn = true
  let running = true
  await page.clock.install()
  await page.route('https://farm.test/**', async route => {
    const request = route.request()
    const { pathname, search } = new URL(request.url())
    if (request.method() === 'HEAD') {
      calls.push('session')
      return route.fulfill({status: signedIn ? 200 : 401, headers: {'X-Farm-Signout': 'true'}})
    }
    if (pathname.startsWith('/api/')) {
      calls.push(request.method() + ' ' + pathname + search)
      if (search) return route.fulfill({json: []})
      if (pathname.endsWith('/telemetry')) return route.fulfill({json: {status: 'waiting'}})
      if (request.method() === 'POST') running = false
      return route.fulfill({json: {online:true, ready:true, automationMode: running ? 'running' : 'paused',
        commandedMask:0, dosingArmed:false, job:null}})
    }
    const response = await page.request.get('http://127.0.0.1:18080' + pathname)
    return route.fulfill({ response })
  })
  await page.goto('https://farm.test/?view=' + view)
  await expect(page.getByText('Automation running', {exact:true})).toBeVisible()
  await expect(page.getByRole('button', {name:'Sign out'})).toBeVisible()
  return {calls, expire: () => { signedIn = false }}
}

async function visibility(page: Page, hidden: boolean) {
  await page.evaluate(value => {
    Object.defineProperty(document, 'hidden', { configurable:true, value })
    document.dispatchEvent(new Event('visibilitychange'))
  }, hidden)
}

test('hosted overview budgets reads and suspends them while hidden or signed out', async ({page}) => {
  const {calls, expire} = await hosted(page, 'telemetry')
  await expect.poll(() => calls.length).toBe(6)
  await page.clock.fastForward(7000)
  expect(calls).toHaveLength(6)
  await page.clock.fastForward(4000)
  await expect.poll(() => calls.length).toBe(7)
  expect(calls.at(-1)).toBe('GET /api/v1/telemetry')
  await visibility(page, true)
  await page.clock.fastForward(360000)
  expect(calls).toHaveLength(7)
  await visibility(page, false)
  await expect.poll(() => calls.length).toBe(13)
  expire()
  await page.clock.fastForward(61000)
  await expect(page.getByRole('heading', {name:'Your session has ended'})).toBeVisible()
  const stopped = calls.length
  await page.clock.fastForward(360000)
  expect(calls).toHaveLength(stopped)
})

test('hosted controls switch from idle to fast acknowledgment reads without replaying a command', async ({page}) => {
  const {calls} = await hosted(page, 'wifi-outlets')
  await page.clock.fastForward(7000)
  expect(calls).toHaveLength(2)
  await page.getByRole('button', {name:'Pause automation'}).click()
  await expect(page.getByText('Automation paused', {exact:true})).toBeVisible()
  await page.clock.fastForward(600)
  const reads = () => calls.filter(c => c === 'GET /api/v1/wifi-outlets').length
  await expect.poll(reads).toBeGreaterThan(1)
  await page.clock.fastForward(9000)
  await expect.poll(reads).toBeGreaterThan(2)
  const idle = reads()
  await page.clock.fastForward(3000)
  expect(reads()).toBe(idle)
  expect(calls.filter(c => c.startsWith('POST'))).toEqual(['POST /api/v1/wifi-outlets'])
})
