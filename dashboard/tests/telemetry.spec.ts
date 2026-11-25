import { test, expect } from '@playwright/test'

// The fixture travels over HTTP to a separate loopback listener. No browser mocks,
// board, Wi-Fi credentials or production token participate in this test.
test('device reports reach the read-only dashboard independently of simulation', async ({page,request}) => {
  await page.goto('/')
  await page.getByRole('link',{name:'Device telemetry'}).first().click()
  await expect(page.getByRole('status')).toHaveText('Waiting for first report')
  const receipt = await request.post('http://127.0.0.1:18081/api/v1/telemetry', {
    headers:{Authorization:'Bearer fixture-only-token'},
    data:{source:'fixture',readings:{ph:6.25,ec:342,water:20,air:21,humidity:null}},
  })
  expect(receipt.status()).toBe(204)
  await expect(page.getByText(/Simulated device report/)).toBeVisible()
  await expect(page.getByText('6.25 pH')).toBeVisible()
  await expect(page.getByText('342 circuit units')).toBeVisible()
  await expect(page.getByText('Unavailable',{exact:true})).toBeVisible()
  await expect(page.getByText(/Dosing disabled/)).toBeVisible()
  expect((await (await request.get('/api/v1/state')).json()).dosing.enabled).toBe(false)
})
