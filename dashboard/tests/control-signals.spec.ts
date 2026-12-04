import { expect, test } from '@playwright/test'

const screens = [
  { view: 'telemetry', section: 'Automation', row: 'dl > div' },
  { view: 'wifi-outlets', section: 'Climate and lighting', row: 'article' },
]

for (const { view, section, row } of screens) {
  test(`${section} outlet lights follow reported commands and clear when offline`, async ({ page }) => {
    let online = true
    let commandedMask: number | undefined = 5
    let waitingForEC = true
    const writes: string[] = []
    await page.route('**/api/v1/wifi-outlets', route => {
      if (route.request().method() !== 'GET') writes.push(route.request().method())
      return route.fulfill({
        headers: { 'X-Farm-Automation-Only': 'true' },
        json: { online, ready: online, automationMode: 'running', commandedMask, dosingArmed: true, dosingWaitingForEc: waitingForEC, job: null },
      })
    })
    await page.goto('/?view=' + view)
    const panel = page.getByRole('region', { name: section, exact: true })
    const lamp = (name: string) => panel.locator(row).filter({ hasText: name }).locator('.control-signal')
    const heater = lamp('Water heater')
    const light = lamp('Grow light')
    const fan = lamp('Fan')
    await expect(page.locator('.control-signal').filter({hasText:'Automation running'})).toHaveAttribute('data-state', 'on')
    await expect(page.locator('.control-signal').filter({hasText:'Waiting for EC'})).toHaveAttribute('data-state', 'attention')
    await expect(heater).toHaveAttribute('data-state', 'on')
    await expect(heater).toHaveText('Commanded on')
    await expect(light).toHaveAttribute('data-state', 'on')
    await expect(fan).toHaveAttribute('data-state', 'off')
    await expect(fan).toHaveText('Commanded off')
    await heater.click()

    // An offline packet can still carry the last valid command mask.
    online = false
    await expect(page.locator('.control-signal').filter({hasText:'Controller offline'})).toHaveAttribute('data-state', 'unknown')
    for (const signal of [heater, light, fan]) {
      await expect(signal).toHaveAttribute('data-state', 'unknown')
      await expect(signal).toHaveText('Unavailable')
    }

    online = true
    waitingForEC = false
    commandedMask = 0
    await expect(heater).toHaveAttribute('data-state', 'off')
    await expect(page.locator('.control-signal').filter({hasText:'Armed'})).toHaveAttribute('data-state', 'on')
    commandedMask = undefined
    await expect(heater).toHaveAttribute('data-state', 'unknown')
    await expect(heater).toHaveText('Unavailable')
    expect(writes).toEqual([])
  })
}
