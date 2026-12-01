/** User-visible acceptance tests against the real Go API, not canned UI fixtures.
 * No real device state exists. Screenshots/traces remain ignored local artifacts.
 */
import { test, expect } from '@playwright/test'
import type { Locator, Page, Request } from '@playwright/test'

test.beforeEach(async ({ request }) => { await request.post('/api/v1/reset', { data: {} }) })

/** Exercise a fresh explicit user click after a definitive heartbeat-busy rejection.
 * Accepted/uncertain requests are never retried. Each rejected click must leave
 * modeled outputs off and produce no background resubmission by the application.
 */
async function explicitRun(page: Page, button: Locator, action: 'test' | 'on' | 'climate_test') {
  let submitted = 0
  const count = (request: Request) => {
    if (request.url().endsWith('/api/v1/commands') && request.method() === 'POST' &&
        request.postDataJSON().action === action) submitted++
  }
  page.on('request', count)
  try {
    for (let attempt = 0; attempt < 5; attempt++) {
      await expect(button).toBeVisible()
      const [response] = await Promise.all([
        page.waitForResponse(response =>
          response.url().endsWith('/api/v1/commands') &&
          response.request().method() === 'POST' &&
          response.request().postDataJSON().action === action),
        // Heartbeat polling can disable the button between Playwright's
        // actionability check and mouseup, silently suppressing that click.
        // Check enabled and dispatch one click in the same browser task. Poll
        // only while disabled; never repeat a click that dispatched a request.
        expect.poll(() => button.evaluate((element: HTMLButtonElement) => {
          if (element.disabled) return false
          element.click()
          return true
        })).toBe(true),
      ])
      expect(submitted).toBe(attempt + 1)
      if (response.status() === 202) return
      expect(response.status()).toBe(409)
      expect((await response.json()).error.code).toBe('not_ready')
      await expect(page.getByText(/No command is retried automatically/)).toBeVisible()
      await expect(page.getByText('OFF · model', { exact: true })).toHaveCount(4)
      await page.waitForResponse(async response => {
        if (!response.url().endsWith('/api/v1/state') || !response.ok()) return false
        const state = await response.json()
        return state.link.state === 'ready' && !state.link.awaitingAck
      })
      expect(submitted).toBe(attempt + 1)
    }
    throw new Error('No explicit click was accepted between heartbeats')
  } finally {
    page.off('request', count)
  }
}

test('explicit connection, timed outlet test, and no automatic restart', async ({ page }) => {
  const errors: string[] = []; page.on('pageerror', error => errors.push(error.message))
  await page.goto('/')
  await expect(page.getByText('Simulation mode', { exact: true })).toBeVisible()
  await expect(page.getByText('Dosing disabled', { exact: true })).toBeVisible()
  const outlet = page.getByRole('article', { name: 'Outlet 2', exact: true })
  await expect(outlet.getByRole('button', { name: 'Test · 3s' })).toBeDisabled()
  await page.getByRole('button', { name: 'Connect simulation' }).click()
  await explicitRun(page, outlet.getByRole('button', { name: 'Test · 3s' }), 'test')
  await expect(outlet.getByText('ON · model', { exact: true })).toBeVisible()
  await expect(outlet.getByText('HIGH = ON')).toBeVisible()
  await expect(outlet.getByText('OFF · model', { exact: true })).toBeVisible({ timeout: 7000 })
  await expect(outlet.getByRole('button', { name: 'Test · 3s' })).toBeDisabled()
  await expect(page.getByText('Run completed. Reconnect before a new run.')).toBeVisible()
  expect(errors).toEqual([])
})

test('sensor failure, stale readings, lost ACK and explicit recovery', async ({ page }) => {
  await page.goto('/')
  await page.getByLabel('Active scenario').selectOption('sensor_missing')
  await expect(page.getByRole('article', { name: 'pH reading', exact: true })).toContainText('Sensor missing')
  await page.getByRole('button', { name: 'Restore healthy readings' }).click()
  await expect(page.getByRole('article', { name: 'pH reading', exact: true })).toContainText('Fresh sample')
  await page.getByLabel('Active scenario').selectOption('sensor_stale')
  await expect(page.getByText('Stale reading', { exact: true })).toHaveCount(5)
  await page.getByLabel('Active scenario').selectOption('lost_ack')
  await page.getByRole('button', { name: 'Connect simulation' }).click()
  await expect(page.getByText('Acknowledgment timed out. No automatic retry.')).toBeVisible()
  await expect(page.getByRole('button', { name: 'Test · 3s' }).first()).toBeDisabled()
  await page.getByRole('button', { name: 'Restore healthy readings' }).click()
  await expect(page.getByRole('button', { name: 'Test · 3s' }).first()).toBeDisabled()
})

test('API errors disable controls without pretending outputs are off', async ({ page }) => {
  await page.goto('/')
  await expect(page.getByText('API connected', { exact: true })).toBeVisible()
  await page.route('**/api/v1/state', route => route.abort())
  await expect(page.getByText('API connection lost. Displaying the last received state.')).toBeVisible()
  await expect(page.getByRole('button', { name: 'Connect simulation' })).toBeDisabled()
  await expect(page.getByRole('button', { name: 'Test · 3s' }).first()).toBeDisabled()
  await page.unroute('**/api/v1/state')
  await expect(page.getByText('API connected', { exact: true })).toBeVisible()
})

test('mobile layout, chart selector, and stop-all command', async ({ page }) => {
  await page.setViewportSize({ width: 390, height: 844 })
  await page.goto('/')
  await page.getByLabel('Trend sensor').selectOption('ec')
  await expect(page.getByRole('img', { name: 'Conductivity simulated trend in µS/cm' })).toBeVisible()
  expect(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth)).toBe(true)
  await page.getByRole('button', { name: 'Connect simulation' }).click()
  const testButton = page.getByRole('article', { name: 'Outlet 1', exact: true }).getByRole('button', { name: 'On · 30s' })
  await explicitRun(page, testButton, 'on')
  await expect(page.getByText('ON · model', { exact: true })).toBeVisible()
  await page.getByRole('button', { name: 'Stop all' }).click()
  await expect(page.getByText('OFF · model', { exact: true })).toHaveCount(4)
  await page.screenshot({ path: 'test-results/mobile.png', fullPage: true })
})

test('desktop workspace renders without overflow and publishes a contract', async ({ page, request }) => {
  await page.goto('/')
  await expect(page.getByRole('heading', { name: 'Outlet controls', exact: true })).toBeVisible()
  expect(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth)).toBe(true)
  const contract = await request.get('/api/v1/openapi.json')
  expect(contract.ok()).toBe(true)
  expect((await contract.json()).openapi).toBe('3.1.0')
  await page.screenshot({ path: 'test-results/desktop.png', fullPage: true })
})


test('climate demands clear independently when readings fail', async ({ page }) => {
  await page.goto('/')
  const scenario = page.getByLabel('Active scenario')
  const heater = page.getByRole('article', { name: 'Heater decision' })
  const fan = page.getByRole('article', { name: 'Fan decision' })
  await scenario.selectOption('climate_cold')
  await expect(heater).toContainText('Heat requested')
  await scenario.selectOption('climate_hot')
  await expect(fan).toContainText('Temperature demand: on')
  await scenario.selectOption('climate_missing_air')
  await expect(fan).toContainText('Temperature demand: off')
  await expect(heater).toContainText('Heat off')
  await expect(fan).toContainText('Temperature demand: off')
  await expect(fan).toContainText('Humidity demand: on')
  await scenario.selectOption('climate_stale_humidity')
  await expect(fan).toContainText('Humidity: stale')
  await expect(fan).toContainText('Fan off')
  await expect(heater).toContainText('Heat requested')
  await scenario.selectOption('climate_missing_water')
  await expect(heater).toContainText('Water temperature: missing')
  await expect(heater).toContainText('Heat off')
  await expect(fan).toContainText('Temperature demand: on')
  await scenario.selectOption('climate_stale_water')
  await expect(heater).toContainText('Water temperature: stale')
  await expect(heater).toContainText('Heat off')
  await expect(fan).toContainText('Fan requested')
  await expect(page.getByText('OFF · model', { exact: true })).toHaveCount(4)
  await expect(page.getByText('Dosing disabled', { exact: true })).toBeVisible()
})


test('dosing advice responds to synthetic readings with pumps disabled', async ({ page }) => {
  await page.goto('/')
  const scenario = page.getByLabel('Active scenario')
  const ph = page.getByRole('article', { name: 'pH recommendation' })
  const nutrients = page.getByRole('article', { name: 'Nutrient recommendation' })
  await scenario.selectOption('dosing_low')
  await expect(ph).toContainText('Low pH needs attention')
  await expect(ph).toContainText('No pH dose recommended.')
  await expect(nutrients).toContainText('Add nutrients A + B')
  await scenario.selectOption('sensor_stale')
  await expect(ph).toContainText('No pH adjustment')
  await expect(nutrients).toContainText('Requires fresh, valid EC')
  await scenario.selectOption('dosing_high_ph')
  await expect(ph).toContainText('pH Down recommended')
  await expect(ph).toContainText('Pump 3 · I²C 0x01')
  await scenario.selectOption('dosing_unknown_units')
  await expect(nutrients).toContainText('EC units are unconfirmed.')
  await scenario.selectOption('sensor_missing')
  await expect(ph).toContainText('Requires a fresh, valid pH reading.')
  await expect(page.getByText('Dosing disabled', { exact: true })).toBeVisible()
  await expect(page.getByText('OFF · model', { exact: true })).toHaveCount(4)
})

test('simultaneous climate requests have separate acknowledgments and no replay after restart', async ({ page }) => {
  await page.goto('/')
  const scenario = page.getByLabel('Active scenario')
  const heater = page.getByRole('article', { name: 'Heater decision' })
  const fan = page.getByRole('article', { name: 'Fan decision' })
  const ack = (card: typeof fan) => card.locator('dl div').filter({ hasText: 'last ACK' }).locator('dd')
  await scenario.selectOption('climate_both')
  await expect(heater).toContainText('Heat requested')
  await expect(fan).toContainText('Fan requested')
  await page.getByRole('button', { name: 'Connect simulation' }).click()
  await explicitRun(page, page.getByRole('button', { name: 'Test heater and fan' }), 'climate_test')
  await expect(ack(heater)).toHaveText('ON')
  await expect(ack(fan)).toHaveText('ON')
  await expect(fan.getByRole('button')).toBeDisabled()
  await scenario.selectOption('climate_stale_water')
  await expect(heater).toContainText('Heat off')
  await expect(ack(heater)).toHaveText('OFF')
  await expect(ack(fan)).toHaveText('ON')
  await page.getByRole('button', { name: 'Restart simulated Uno' }).click()
  await expect(ack(fan)).toHaveText('Unknown')
  await expect(ack(heater)).toHaveText('Unknown')
  await expect(fan).toContainText('Fan requested')
  await page.getByRole('button', { name: 'Connect simulation' }).click()
  await expect(ack(fan)).toHaveText('OFF')
  await expect(page.getByText('Dosing disabled', { exact: true })).toBeVisible()
})

test('plain-water calibration isolates examples and persists independent pump trials', async ({ page }) => {
  await page.goto('/')
  const panel = page.getByRole('region', { name: 'Pump calibration' })
  const pump = panel.getByRole('article', { name: 'Calibration pump 1', exact: true })
  await expect(panel.getByRole('article')).toHaveCount(3)
  await expect(pump).toContainText('0x04')
  await expect(pump).toContainText('9.6 mL, 9.6 mL')
  await expect(pump).toContainText('1.0 mL')
  await expect(panel.getByLabel('Calibration pump 2')).toContainText('10.0 mL')
  await expect(panel.getByLabel('Calibration pump 2')).toContainText('Untested')
  await expect(panel.getByLabel('Calibration pump 3')).toContainText('10.4 mL')
  const enter = async (seconds: string, ml: string) => {
    await panel.getByLabel('Run time (s)').fill(seconds)
    await panel.getByLabel('Collected water (mL)').fill(ml)
    await panel.getByRole('button', { name: 'Record trial' }).click()
  }
  await panel.getByLabel('Show simulated example trials').check()
  await expect(panel).toContainText('30.1 mL/min')
  await expect(pump).toContainText('Needs measurement')
  await panel.getByLabel('Show simulated example trials').uncheck()
  await enter('0', '1')
  await expect(panel.getByRole('alert')).toContainText('positive run time')
  await enter('10', '4')
  await expect(pump).toContainText('Repeat to check consistency')
  await enter('20', '10')
  await expect(pump).toContainText('28 mL/min · Trial range 24–30')
  await page.reload()
  await expect(pump).toContainText('2 entered trials')
  await panel.getByRole('combobox').selectOption('1')
  await enter('5','0')
  await expect(panel.getByRole('article', {name:'Calibration pump 2'})).toContainText('Check delivery')
  await panel.getByRole('button', {name:'Remove trial 1'}).click()
  await expect(panel.getByRole('article', {name:'Calibration pump 2'})).toContainText('Needs measurement')
  await expect(pump).toContainText('2 entered trials')
  await expect(page.getByText('Dosing disabled', {exact:true})).toBeVisible()
})
