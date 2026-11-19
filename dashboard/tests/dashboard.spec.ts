/** User-visible acceptance tests against the real Go API, not canned UI fixtures.
 * No real device state exists. Screenshots/traces remain ignored local artifacts.
 */
import { test, expect } from '@playwright/test'

test.beforeEach(async ({ request }) => { await request.post('/api/v1/reset', { data: {} }) })

test('explicit connection, timed outlet test, and no automatic restart', async ({ page }) => {
  const errors: string[] = []; page.on('pageerror', error => errors.push(error.message))
  await page.goto('/')
  await expect(page.getByText('Simulation mode', { exact: true })).toBeVisible()
  await expect(page.getByText('Dosing disabled', { exact: true })).toBeVisible()
  const outlet = page.getByRole('article', { name: 'Outlet 2', exact: true })
  await expect(outlet.getByRole('button', { name: 'Test · 3s' })).toBeDisabled()
  await page.getByRole('button', { name: 'Connect simulation' }).click()
  await expect(outlet.getByRole('button', { name: 'Test · 3s' })).toBeEnabled()
  await outlet.getByRole('button', { name: 'Test · 3s' }).click()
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
  await expect(testButton).toBeEnabled(); await testButton.click()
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
