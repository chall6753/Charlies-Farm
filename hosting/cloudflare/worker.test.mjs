import assert from 'node:assert/strict'
import test from 'node:test'
import worker from './worker.mjs'

test('only projected readings and the two approved photos reach spectators', async () => {
  const entries = new Map()
  const env = {
    FARM_PUBLISH_TOKEN: 'fixture-only-secret-with-over-32-characters',
    ADMIN_URL: 'https://admin.example.com/?view=wifi-outlets',
    FARM_PUBLIC: {
      batch: statements => Promise.all(statements.map(statement => statement.run())),
      prepare(sql) {
        return { bind: (key, version, content) => ({
          all: async () => ({ results: [...entries].filter(([name, row]) => name.startsWith('trend-') && row.version >= key && row.version <= version).map(([, row]) => row) }),
          first: async column => column ? entries.get(key)?.[column] : entries.get(key),
          async run() {
            assert.match(sql, /INSERT INTO publication/)
            if (entries.get(key)?.version > version) return { meta: { changes: 0 } }
            entries.set(key, { version, content: content instanceof ArrayBuffer ? Array.from(new Uint8Array(content)) : content })
            return { meta: { changes: 1 } }
          },
        }) }
      },
    },
  }
  const request = (path, options) => worker.fetch(new Request('https://farm.example.com' + path, options), env)
  const put = (path, type, body, other) => request(path, {
    method: 'PUT', body,
    headers: { Authorization: 'Bearer ' + env.FARM_PUBLISH_TOKEN, 'Content-Type': type, ...other },
  })
  assert.equal((await request('/publish/telemetry', { method: 'PUT' })).status, 401)
  const readings = {
    airTemperatureC: 20, relativeHumidityPct: 50, waterTemperatureC: null,
    ph: 7, ecCircuitUnits: 300, privateProbe: 'secret',
  }
  const crops = [{ Romaine: 2 }, {}, { Oakleaf: 1 }]
  const report = { mode: 'live', status: 'current', updatedAt: new Date().toISOString(), readings, crops, privateID: 'secret' }
  assert.equal((await put('/publish/telemetry', 'application/json', JSON.stringify({ ...report, mode: 'simulation' }))).status, 400)
  assert.equal((await put('/publish/telemetry', 'application/json', JSON.stringify(report))).status, 204)
  const [sample] = await (await request('/api/spectator/history')).json()
  assert.equal(sample.at, report.updatedAt)
  assert.deepEqual(sample.readings, { airTemperatureC: 20, relativeHumidityPct: 50, waterTemperatureC: null, ph: 7, ecCircuitUnits: 300 })
  const photo = new Uint8Array([0xff, 0xd8, 0xff, 0xd9])
  assert.equal((await put('/publish/photo', 'image/jpeg', photo, { 'X-Photo-Date': '2026-02-30' })).status, 400)
  assert.equal((await put('/publish/photo', 'image/jpeg', photo, { 'X-Photo-Date': '2026-11-29' })).status, 204)
  assert.equal((await put('/publish/photo', 'image/jpeg', photo, { 'X-Photo-Date': '2026-11-28' })).status, 409)
  assert.equal((await request('/publish/photo/earlier', {method:'PUT'})).status, 401)
  assert.equal((await request('/photo/earlier.jpg')).status, 404)
  assert.equal((await put('/publish/photo/earlier', 'image/jpeg', photo, { 'X-Photo-Date': '2026-11-22' })).status, 204)
  assert.equal((await request('/photo/earlier.jpg')).headers.get('Content-Type'), 'image/jpeg')
  assert.equal((await request('/photo/2026-11-22.jpg')).status, 404)
  assert.equal((await request('/assets/grow-camera/live.mp4')).status, 404)
  const publicData = await (await request('/api/spectator')).json()
  assert.deepEqual(publicData.crops, crops)
  assert.equal((await request('/api/v1/grows')).status, 404)
  assert.equal((await request('/api/v1/grows', {method:'POST'})).status, 405)
  const plant = { variety: 'Bibb', ageDays: 11, harvest: '2027-01-04', planted:'2026-11-20' }
  const tent = [[null, {...plant, notes:'private', id:23, picks:[1]}, plant], [null], [null]]
  const sendTent = rows => put('/publish/telemetry', 'application/json', JSON.stringify({...report, tent:rows}))
  assert.equal((await sendTent(tent)).status, 204)
  const withMap = await (await request('/api/spectator')).json()
  assert.deepEqual(withMap.tent, [[null, plant, plant], [null], [null]])
  assert.deepEqual(withMap.crops, [{Bibb:2},{},{}])
  assert.doesNotMatch(entries.get('telemetry.json').content, /private|picks|notes/)
  const frames = ['2026-11-20','2026-11-28']
  const film = '/photo/timelapse.jpg'
  assert.equal((await request('/publish/timelapse',{method:'PUT'})).status,401)
  const upload = dates => put('/publish/timelapse','image/jpeg',photo,{'X-Photo-Date':dates.join()})
  assert.equal((await upload([...frames].reverse())).status,400)
  assert.equal((await upload(frames)).status,204)
  assert.equal((await request(film)).status,404)
  const withFrames = dates => put('/publish/telemetry','application/json',JSON.stringify({...report,tent,frames:dates}))
  await withFrames(['2026-11-19',...frames])
  assert.equal((await (await request('/api/spectator')).json()).frames,undefined)
  await withFrames(frames)
  const grid = await request(film)
  assert.equal(grid.headers.get('X-Frame-Dates'),frames.join())
  assert.deepEqual(new Uint8Array(await grid.arrayBuffer()),photo)
  await withFrames([...frames,'2026-11-29'])
  assert.equal((await request(film)).status,404)
  for (const planted of [undefined, '2026-02-30', '2027-01-04', '2027-02-01', '2020-01-01', {notes:'private'}]) {
    assert.equal((await sendTent([[{...plant, planted}], [null], [null]])).status, 204)
    const legacy = await (await request('/api/spectator')).json()
    assert.deepEqual(legacy.tent[0][0], {variety:'Bibb', ageDays:11, harvest:'2027-01-04'})
  }
  for (const invalid of [[], [[plant],[],[]], [Array(25).fill(null),[null],[null]],
    [[{...plant, ageDays:-1}],[null],[null]], [[null],[{...plant, harvest:'2026-02-30'}],[null]]]) {
    assert.equal((await sendTent(invalid)).status, 204)
    const fresh = await (await request('/api/spectator')).json()
    assert.equal(fresh.tent, undefined)
    assert.equal(fresh.status, 'current')
  }
  await put('/publish/telemetry', 'application/json', JSON.stringify({ ...report, crops: [{ notes: 'private' }, {}, {}] }))
  assert.equal((await (await request('/api/spectator')).json()).crops, undefined)
  assert.equal(publicData.photoDate, '2026-11-29')
  assert.equal(publicData.earlierPhotoDate, '2026-11-22')
  assert.equal(publicData.readings.waterTemperatureC, null)
  assert.equal(publicData.readings.privateProbe, undefined)
  assert.equal(publicData.privateID, undefined)
  assert.equal((await request('/photo/latest.jpg')).headers.get('Content-Type'), 'image/jpeg')
  assert.equal((await request('/api/camera')).status, 404)
  assert.equal((await request('/api/v1/wifi-outlets')).status, 404)
  assert.equal((await request('/api/v1/wifi-outlets', { method: 'POST' })).status, 405)
  assert.equal((await request('/admin')).headers.get('Location'), env.ADMIN_URL)
  entries.get('telemetry.json').content = JSON.stringify({ ...report, tent, updatedAt: new Date(Date.now() - 100_000).toISOString() })
  const stale = await (await request('/api/spectator')).json()
  assert.equal(stale.status, 'stale')
  assert.equal(stale.readings, null)
  assert.equal(stale.tent, undefined)
  assert.equal((await request(film)).status,404)
  assert.equal(stale.photoDate, '2026-11-29')
})
