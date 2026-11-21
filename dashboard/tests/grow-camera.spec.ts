import { test, expect } from '@playwright/test'

test('camera panel works before hardware is configured', async ({ page }) => {
  await page.goto('/')
  const panel = page.getByRole('region', { name: 'Grow Camera' })
  await expect(panel.getByText('Configure the daily photo archive to start tracking growth.')).toBeVisible()
  await expect(panel.getByRole('button', { name: 'Open live view' })).toHaveCount(0)
})

test('camera panel loads a live player on demand and compares selected dates', async ({ page }) => {
  await page.route('**/api/camera', route => route.fulfill({
    json: { liveEnabled: true, archiveEnabled: true, dates: ['2026-11-21', '2026-11-20', '2026-11-19'] },
  }))
  await page.route('**/api/camera/*.jpg', route => route.fulfill({
    contentType: 'image/svg+xml', body: '<svg xmlns="http://www.w3.org/2000/svg" width="20" height="10"/>',
  }))
  await page.route('http://127.0.0.1:1984/stream.html?**', route => route.fulfill({
    contentType: 'text/html', body: '<p>Test stream player</p>',
  }))
  await page.goto('/')
  const panel = page.getByRole('region', { name: 'Grow Camera' })
  await expect(panel.getByLabel('First photo')).toHaveValue('2026-11-20')
  await expect(panel.getByLabel('Second photo')).toHaveValue('2026-11-21')
  await panel.getByLabel('First photo').selectOption('2026-11-19')
  await expect(panel.getByRole('img', { name: 'Grow tray on 2026-11-19' })).toHaveJSProperty('naturalWidth', 20)
  await expect(panel.getByRole('img', { name: 'Grow tray on 2026-11-21' })).toHaveJSProperty('naturalWidth', 20)

  await panel.getByRole('button', { name: 'Open live view' }).click()
  await expect(page.frameLocator('iframe[title="Grow Camera live view"]').getByText('Test stream player')).toBeVisible()
  await panel.getByRole('button', { name: 'Close live view' }).click()
  await expect(panel.locator('iframe')).toHaveCount(0)
})
