// Browser tests launch an isolated local simulator. They never contact a board
// or hosted service. Use an installed Edge, or set PLAYWRIGHT_CHANNEL=chromium.
import { defineConfig } from '@playwright/test'
import { randomUUID } from 'node:crypto'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
const testHistory = join(tmpdir(), 'farm-test-' + randomUUID())
const dashboardDir = process.env.FARM_TEST_DASHBOARD_DIR ?? '../dashboard/dist'
export default defineConfig({
  testDir: './tests', fullyParallel: false, workers: 1,
  timeout: 30000, expect: { timeout: 7000 },
  use: { baseURL: 'http://127.0.0.1:18080', channel: process.env.PLAYWRIGHT_CHANNEL || 'msedge', viewport: { width: 1512, height: 1100 }, trace: 'retain-on-failure' },
  webServer: { command: `go -C ../backend run ./cmd/simulator -port 18080 -telemetry-listen 127.0.0.1:18081 -telemetry-history "${testHistory}" -web "${dashboardDir}"`, env: { FARM_TELEMETRY_TOKEN: 'fixture-only-token' }, cwd: '.', url: 'http://127.0.0.1:18080/api/v1/health', reuseExistingServer: false, timeout: 120000 },
})
