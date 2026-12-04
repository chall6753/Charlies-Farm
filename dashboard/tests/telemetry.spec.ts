import { test, expect } from '@playwright/test'

// The fixture travels over HTTP to a separate loopback listener. No browser mocks,
// board, Wi-Fi credentials or production token participate in this test.
test('device reports reach the read-only dashboard independently of simulation', async ({page,request}) => {
  await page.goto('/')
  await page.getByRole('link',{name:'Device telemetry'}).first().click()
  await expect(page.getByRole('status', {name: 'Telemetry receiver'})).toHaveText('Waiting for first report')
  const receipt = await request.post('http://127.0.0.1:18081/api/v1/telemetry', {
    headers:{Authorization:'Bearer fixture-only-token'},
    data:{source:'fixture',readings:{ph:6.25,ec:342,water:20,air:21,humidity:null}},
  })
  expect(receipt.status()).toBe(204)
  await expect(page.getByText(/Simulated device report/)).toBeVisible()
  const readings = page.getByRole('region', {name:'Current device readings'})
  await expect(readings.getByText('6.25 pH',{exact:true})).toBeVisible()
  await expect(readings.getByText('342 circuit units',{exact:true})).toBeVisible()
  await expect(readings.getByText('Unavailable',{exact:true})).toBeVisible()
  await expect(page.getByText(/Dosing disabled/)).toBeVisible()
  await expect(page.getByText('Waiting for two sensor reports to plot a trend.')).toBeVisible()
  expect((await request.post('http://127.0.0.1:18081/api/v1/telemetry', {
    headers:{Authorization:'Bearer fixture-only-token'},
    data:{source:'fixture',readings:{ph:6.27,ec:346,water:20,air:21,humidity:55}},
  })).status()).toBe(204)
  await expect(page.getByRole('img',{name:'pH simulated trend in pH'})).toBeVisible()
  await page.getByLabel('Trend sensor').selectOption('ec')
  await expect(page.getByRole('img',{name:'Conductivity simulated trend in circuit units'})).toBeVisible()
  expect((await (await request.get('/api/v1/state')).json()).dosing.enabled).toBe(false)
})

test('outlet automation exposes the dosing review and blocks arming', async ({page}) => {
  let posted = false
  await page.route('**/api/v1/wifi-outlets', async route => {
    if (route.request().method() !== 'GET') posted = true
    await route.fulfill({
      headers: {'X-Farm-Automation-Only':'true'},
      json: {online:true, ready:true, automationMode:'running', commandedMask:5,
        dosingReady:false, dosingArmed:false, dosingReview:true, job:null},
    })
  })
  await page.goto('/?view=wifi-outlets')
  await expect(page.getByRole('navigation').getByRole('link',{name:'Outlet controls'})).toHaveAttribute('aria-current','page')
  await expect(page.getByText('Automation running',{exact:true})).toBeVisible()
  await expect(page.getByText('Review required',{exact:true})).toBeVisible()
  await expect(page.getByRole('button',{name:'Arm dosing'})).toBeDisabled()
  await expect(page.getByRole('button',{name:'Pause automation'})).toBeEnabled()
  await expect(page.getByRole('article').filter({hasText:'Grow light'})).toContainText('Commanded on')
  expect(posted).toBe(false)
})

test('saved ESP32 trends reappear on reload before the next live report', async ({page}) => {
  await page.route('**/api/v1/telemetry*', async route => {
    if (new URL(route.request().url()).searchParams.get('history') === '24h') {
      const readings = {ph:6.25,ec:342,water:20,air:21,humidity:null}
      await route.fulfill({json:[
        { at:'2026-11-30T03:12:00Z', readings },
        { at:'2026-11-30T03:13:00Z', readings:{...readings,ph:6.30} },
      ]})
    } else {
      await route.fulfill({json:{status:'waiting',receivedAt:null,report:null}})
    }
  })
  await page.goto('/?view=telemetry')
  await expect(page.getByRole('status', {name: 'Telemetry receiver'})).toHaveText('Waiting for first report')
  await expect(page.getByRole('img',{name:'pH ESP32 trend in pH'}).locator('path')).toHaveCount(1)
  await page.reload()
  await expect(page.getByRole('img',{name:'pH ESP32 trend in pH'}).locator('path')).toHaveCount(1)
  await expect(page.getByText(/Last 24 hours/)).toBeVisible()
  const inspector = page.getByRole('slider', {name:'Inspect pH history'})
  await inspector.focus()
  await inspector.press('Home')
  await expect(inspector).toHaveAttribute('aria-valuetext', /6.25 pH/)
  await page.getByRole('button', {name:'Back to latest'}).click()
  await expect(inspector).toHaveAttribute('aria-valuetext', /6.3 pH/)

  // Selecting a reading keeps the desktop card grid in place, including on a small tablet.
  await page.setViewportSize({width: 745, height: 900})
  await page.getByRole('button', {name: /Water temperature/}).click()
  await expect(page.getByLabel('Trend sensor')).toHaveValue('water')
  await expect(page.getByRole('img', {name: 'Water temperature ESP32 trend in °C'})).toBeVisible()
  expect(await page.evaluate(() => window.scrollY)).toBe(0)
  expect(await page.evaluate(() => document.documentElement.scrollWidth)).toBe(745)

  await page.setViewportSize({width: 320, height: 640})
  await page.getByRole('button', {name: /Conductivity/}).click()
  await expect(page.getByLabel('Trend sensor')).toHaveValue('ec')
  await expect(page.getByRole('navigation', {name:'Farm workspace'}).getByRole('link', {name:'Overview'})).toBeInViewport()
  expect(await page.evaluate(() => document.documentElement.scrollWidth)).toBe(320)
})

test('overview puts automation beside readings and only links to private controls', async ({page}) => {
  await page.route('**/api/v1/wifi-outlets', route => {
    expect(route.request().method()).toBe('GET')
    return route.fulfill({json:{online:true,ready:true,automationMode:'running',commandedMask:1,
      dosingArmed:false,dosingReview:true,job:null}})
  })
  await page.goto('/?view=telemetry')
  await expect(page.getByRole('heading',{name:'Farm overview'})).toBeVisible()
  await expect(page.getByRole('region',{name:'Automation'})).toContainText('Review required')
  await expect(page.getByRole('region',{name:'Automation'})).toContainText('Commanded on')
  await expect(page.getByRole('button',{name:'Arm dosing'})).toHaveCount(0)
  await expect(page.getByRole('link',{name:'Open live view'})).toHaveAttribute('href','/?view=camera&live=1')
})

test('a hosted session that ends offers sign-in back to the same page', async ({page}) => {
  let signedIn = true
  await page.route('**/sprout.svg', route => route.request().method() === 'HEAD'
    ? route.fulfill({status:signedIn ? 200 : 401, headers:{'X-Farm-Signout':'true'}})
    : route.continue())
  await page.goto('/?view=telemetry&tab=rules')
  await expect(page.getByRole('button', {name:'Sign out'})).toBeVisible()
  signedIn = false
  await page.evaluate(() => document.dispatchEvent(new Event('visibilitychange')))
  await expect(page.getByRole('heading', {name:'Your session has ended'})).toBeVisible()
  await expect(page.getByRole('link', {name:'Sign in again'})).toHaveAttribute('href','/?view=telemetry&tab=rules')
  await expect(page.getByRole('button', {name:'Save rules'})).toHaveCount(0)
})
