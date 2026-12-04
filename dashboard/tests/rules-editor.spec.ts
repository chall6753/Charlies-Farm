import { test, expect } from '@playwright/test'

test('a newer saved rule keeps the operator draft and blocks overwriting it', async ({ page }) => {
  let version = 'first'
  let ecLow = 1300
  let writes = 0
  await page.route('**/api/v1/wifi-outlets?settings=rules', async route => {
    if (route.request().method() !== 'GET') writes++
    await route.fulfill({ json: {
      version, online: true, applied: true, saved: true, controllerSeen: true,
      values: { ecLow, phLow: 550, phHigh: 620, heatOn: 180, heatOff: 200,
        fanOn: 260, fanOff: 240, humidityOn: 750, humidityOff: 650, lightOn: 360, lightOff: 1260 },
    } })
  })
  await page.goto('/?view=telemetry&tab=rules')
  const threshold = page.getByLabel('Nutrients below (µS/cm)')
  const save = page.getByRole('button', { name: 'Save rules' })
  await expect(threshold).toHaveValue('1300')
  await threshold.fill('1410')
  await expect(save).toBeEnabled()

  version = 'second'
  ecLow = 1350
  await expect(page.getByRole('status', { name: 'Draft status' })).toContainText('Saved rules changed')
  await expect(threshold).toHaveValue('1410')
  await expect(save).toBeDisabled()
  await page.getByRole('button', { name: 'Discard changes' }).click()
  await expect(threshold).toHaveValue('1350')
  await expect(page.getByRole('status', { name: 'Draft status' })).toHaveText('No unsaved changes')
  expect(writes).toBe(0)
})
