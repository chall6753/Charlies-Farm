import assert from 'node:assert/strict'
import { test } from 'node:test'
import { sensorAxis, timeAxis } from '../../backend/cmd/spectator/site/chart-scale.mjs'

test('flat values and sensor noise get a readable span in display units', () => {
  for (const [unit, min, max, span] of [
    ['pH', 6.0001, 6.0002, .4], ['µS/cm', 1327, 1327, 100],
    ['circuit units', 0, 0, 100], ['% RH', 99.8, 100, 10],
    ['°C', -2.1, -2, 2], ['°F', 74.6, 74.6, 4],
  ]) {
    const axis = sensorAxis(unit, min, max)
    assert.ok(axis.low <= min && axis.high >= max)
    assert.ok(axis.high - axis.low >= span - 1e-9)
    assert.ok(axis.ticks.length >= 3 && axis.ticks.length <= 9)
    assert.equal(new Set(axis.ticks.map(t => t.label)).size, axis.ticks.length)
    if (unit.startsWith('%')) assert.equal(axis.high, 100)
    if (unit.includes('units')) assert.equal(axis.low, 0)
    if (unit.includes('S/cm')) assert.ok(axis.ticks.every(t => Number.isInteger(t.value)))
  }
})

test('real daily ranges and out-of-range readings remain visible', () => {
  for (const [unit, lo, hi] of [
    ['pH', 5.983, 7.17], ['µS/cm', 1309, 1449], ['°C', 19.896, 24.216],
    ['%', 44.72, 70.767], ['pH', -0.4, 14.2], ['%', -1, 102],
  ]) {
    const { low, high, ticks } = sensorAxis(unit, lo, hi)
    assert.ok(low <= lo && high >= hi)
    assert.ok(ticks.every(tick => tick.value >= low - 1e-9 && tick.value <= high + 1e-9))
  }
})

test('time labels land on clock boundaries, thin on phones, and include seconds for short histories', () => {
  const end = Date.parse('2026-12-03T19:17:21Z')
  const start = end - 86_400_000
  const phone = timeAxis(start, end, 235)
  const desktop = timeAxis(start, end, 800)
  assert.ok(phone.length >= 2 && phone.length < desktop.length)
  assert.ok(desktop.every(t => t.at >= start && t.at <= end && new Date(t.at).getMinutes() === 0))
  const short = timeAxis(end - 20_000, end, 600)
  assert.equal(new Set(short.map(t => t.label)).size, short.length)
  assert.deepEqual(timeAxis(end, end, 600), [])
})
