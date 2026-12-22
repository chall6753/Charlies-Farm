const ranges = {
  airTemperatureC: [-40, 125],
  relativeHumidityPct: [0, 100],
  waterTemperatureC: [-200, 850],
  ph: [0, 14],
  ecCircuitUnits: [0, 1e9],
}
const readingAgeMs = 90_000
const photoKey = 'latest.jpg'
const earlierKey = 'earlier.jpg'
const photoUploads = new Map([['/publish/photo', photoKey], ['/publish/photo/earlier', earlierKey]])
const photoDownloads = new Map([['/photo/latest.jpg', photoKey], ['/photo/earlier.jpg', earlierKey]])
const telemetryKey = 'telemetry.json'
const headers = {
  'Content-Security-Policy': "default-src 'none'; script-src 'self'; style-src 'self'; connect-src 'self'; img-src 'self'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'",
  'X-Content-Type-Options': 'nosniff',
  'Referrer-Policy': 'no-referrer',
}

function response(body, status = 200, extra = {}) {
  return new Response(body, { status, headers: { ...headers, ...extra } })
}

async function authorized(request, secret) {
  const value = request.headers.get('Authorization') ?? ''
  if (!secret || secret.length < 32 || value.length > 512) return false
  const bytes = new TextEncoder()
  const [a, b] = await Promise.all([
    crypto.subtle.digest('SHA-256', bytes.encode(value)),
    crypto.subtle.digest('SHA-256', bytes.encode('Bearer ' + secret)),
  ])
  const expected = new Uint8Array(b)
  return new Uint8Array(a).reduce((diff, byte, i) => diff | (byte ^ expected[i]), 0) === 0
}

async function bodyWithin(request, max) {
  const length = Number(request.headers.get('Content-Length'))
  if (length > max || !request.body) return null
  const data = new Uint8Array(max)
  const reader = request.body.getReader()
  let written = 0
  for (;;) {
    const { done, value } = await reader.read()
    if (done) return data.subarray(0, written)
    if (written + value.length > max) {
      await reader.cancel()
      return null
    }
    data.set(value, written)
    written += value.length
  }
}

function validDate(date) {
  if (!/^\d{4}-\d{2}-\d{2}$/.test(date ?? '')) return false
  const millis = Date.parse(date)
  return Number.isFinite(millis) && new Date(millis).toISOString().slice(0, 10) === date
}

function validVariety(name) {
  return typeof name === 'string' && name.trim() && [...name].length <= 48 && !/\p{Cc}/u.test(name)
}

// Rebuild every occupied slot on both upload and read. Unrecognized fields
// never enter the public response or the latest snapshot in storage.
function publicTent(rows) {
  if (!Array.isArray(rows) || rows.length !== 3) return
  const tent = []
  for (const row of rows) {
    if (!Array.isArray(row) || row.length < 1 || row.length > 24) return
    const slots = []
    for (const plant of row) {
      if (plant === null) { slots.push(null); continue }
      const { variety, ageDays, harvest, planted } = plant
      if (!validVariety(variety) || !Number.isSafeInteger(ageDays) || ageDays < 0 ||
          typeof harvest !== 'string' || !validDate(harvest)) return
      // Older publishers omit the planting date. Keep the existing map usable
      // during rollout and only expose a valid 1–730 day harvest window.
      const slot = { variety, ageDays, harvest }
      if (typeof planted === 'string' && validDate(planted)) {
        const days = (Date.parse(harvest) - Date.parse(planted)) / 86_400_000
        if (days >= 1 && days <= 730) slot.planted = planted
      }
      slots.push(slot)
    }
    tent.push(slots)
  }
  return tent
}

function validFrames(dates) {
  return Array.isArray(dates) && dates.length >= 2 && dates.length <= 48 &&
    dates.every((date,i) => typeof date === 'string' && validDate(date) && (!i || dates[i-1] < date))
}

function project(snapshot, now) {
  const age = now - Date.parse(snapshot?.updatedAt)
  if (snapshot?.mode !== 'live' || snapshot.status !== 'current' ||
      !Number.isFinite(age) || age < -5000 || age >= readingAgeMs ||
      !snapshot.readings || typeof snapshot.readings !== 'object') return null
  const readings = {}
  for (const [name, [low, high]] of Object.entries(ranges)) {
    const value = snapshot.readings[name]
    if (value !== null && (!Number.isFinite(value) || value < low || value > high)) return null
    readings[name] = value
  }
  const report = { mode: 'live', status: 'current', updatedAt: new Date(snapshot.updatedAt).toISOString(), readings }
  // Old open tabs still read counts. The previous publisher only sends counts.
  const tent = publicTent(snapshot.tent)
  if (tent) {
    report.tent = tent
    const starts = tent.flat().filter(p => p?.planted).map(p => p.planted).sort()
    if (starts.length && validFrames(snapshot.frames) && snapshot.frames[0] >= starts[0]) {
      report.frames = snapshot.frames
    }
    report.crops = tent.map(row => {
      const counts = Object.create(null)
      for (const plant of row) if (plant) counts[plant.variety] = (counts[plant.variety] ?? 0) + 1
      return counts
    })
  } else if (Array.isArray(snapshot.crops) && snapshot.crops.length === 3 && snapshot.crops.every(row =>
    row && typeof row === 'object' && !Array.isArray(row) &&
    Object.entries(row).every(([name, count]) => validVariety(name) && Number.isInteger(count) && count > 0) &&
    Object.values(row).reduce((sum, count) => sum + count, 0) <= 24
  )) report.crops = snapshot.crops
  return report
}

async function publish(request, path, env) {
  if (!await authorized(request, env.FARM_PUBLISH_TOKEN)) return response(null, 401)
  const photoSlot = photoUploads.get(path)
  const film = path === '/publish/timelapse'
  const isPhoto = film || Boolean(photoSlot)
  const kind = isPhoto ? 'image/jpeg' : 'application/json'
  if (request.headers.get('Content-Type') !== kind) return response(null, 415)
  const date = request.headers.get('X-Photo-Date')
  if (isPhoto && !(film ? validFrames(date?.split(',')) : validDate(date))) return response(null, 400)
  // Up to 72 slots with 48-character names, including escaped JSON.
  const body = await bodyWithin(request, isPhoto ? 1_500_000 : 32_768)
  if (!body) return response(null, 413)
  if (isPhoto) {
    if (body.length < 4 || body[0] !== 0xff || body[1] !== 0xd8 ||
        body[body.length - 2] !== 0xff || body[body.length - 1] !== 0xd9) return response(null, 400)
    if (film) {
      // The active window can shrink or expand. Replace its sole grid atomically.
      await env.FARM_PUBLIC.prepare('INSERT INTO publication (name, version, content) VALUES (?, ?, ?) ON CONFLICT(name) DO UPDATE SET version=excluded.version, content=excluded.content')
        .bind('timelapse.jpg', date, body.buffer.slice(0, body.byteLength)).run()
      return response(null, 204)
    }
    return save(env, photoSlot, date, body.buffer.slice(0, body.byteLength))
  } else {
    let snapshot
    try { snapshot = project(JSON.parse(new TextDecoder().decode(body)), Date.now()) } catch { return response(null, 400) }
    if (!snapshot) return response(null, 400)
    // Reuse slots after the 24-hour window, keeping at most one sample per five minutes.
    const bucket = Math.floor(Date.parse(snapshot.updatedAt) / 300_000)
    const [latest] = await env.FARM_PUBLIC.batch([
      upsert(env, telemetryKey, snapshot.updatedAt, JSON.stringify(snapshot)),
      upsert(env, 'trend-' + bucket % 289, snapshot.updatedAt, JSON.stringify(snapshot.readings)),
    ])
    return response(null, latest.meta.changes === 0 ? 409 : 204)
  }
}

function upsert(env, key, version, content) {
  return env.FARM_PUBLIC.prepare(
    `INSERT INTO publication (name, version, content) VALUES (?, ?, ?)
     ON CONFLICT(name) DO UPDATE SET version = excluded.version, content = excluded.content
     WHERE excluded.version >= publication.version`,
  ).bind(key, version, content)
}

async function save(env, key, version, content) {
  const result = await upsert(env, key, version, content).run()
  return response(null, result.meta.changes === 0 ? 409 : 204)
}

function stored(env, column, key) {
  return env.FARM_PUBLIC.prepare(`SELECT ${column} FROM publication WHERE name = ?`).bind(key).first(column)
}

export default {
  async fetch(request, env) {
    const path = new URL(request.url).pathname
    const method = request.method
    if (path === '/publish/telemetry' || path === '/publish/timelapse' || photoUploads.has(path)) {
      return method === 'PUT' ? publish(request, path, env) : response(null, 405, { Allow: 'PUT' })
    }
    if (method !== 'GET' && method !== 'HEAD') return response(null, 405, { Allow: 'GET, HEAD' })
    const head = method === 'HEAD'
    if (path === '/api/spectator/history') {
      const end = Date.now()
      const start = new Date(end - 86_400_000).toISOString()
      const { results } = await env.FARM_PUBLIC.prepare(
        "SELECT version, content FROM publication WHERE name GLOB 'trend-*' AND version BETWEEN ? AND ? ORDER BY version",
      ).bind(start, new Date(end).toISOString()).all()
      const history = results.map(row => ({ at: row.version, readings: JSON.parse(row.content) }))
      return response(head ? null : JSON.stringify(history), 200, {
        'Content-Type': 'application/json; charset=utf-8', 'Cache-Control': 'public, max-age=60',
      })
    }
    if (path === '/api/spectator') {
      const [report, photoDate, earlierDate] = await Promise.all([
        stored(env, 'content', telemetryKey), stored(env, 'version', photoKey), stored(env, 'version', earlierKey),
      ])
      const saved = report && JSON.parse(report)
      const snapshot = project(saved, Date.now()) ?? {
        mode: 'live', status: saved ? 'stale' : 'waiting', updatedAt: saved?.updatedAt ?? null, readings: null,
      }
      return response(head ? null : JSON.stringify({
        ...snapshot, photoDate: photoDate ?? null,
        earlierPhotoDate: earlierDate && photoDate && earlierDate < photoDate ? earlierDate : null,
        adminAvailable: Boolean(env.ADMIN_URL),
      }), 200, { 'Content-Type': 'application/json; charset=utf-8', 'Cache-Control': 'public, max-age=10' })
    }
    if (path === '/photo/timelapse.jpg') {
      const raw = await stored(env, 'content', telemetryKey)
      const frames = raw && project(JSON.parse(raw), Date.now())?.frames
      if (!frames) return response(null, 404)
      const grid = await env.FARM_PUBLIC.prepare('SELECT version, content FROM publication WHERE name = ?')
        .bind('timelapse.jpg').first()
      if (!grid || grid.version !== frames.join(',')) return response(null, 404)
      return response(head ? null : Uint8Array.from(grid.content), 200, {
        'Content-Type': 'image/jpeg', 'Cache-Control': 'no-store', 'X-Frame-Dates': grid.version,
      })
    }
    if (photoDownloads.has(path)) {
      const photo = await stored(env, head ? 'version' : 'content', photoDownloads.get(path))
      if (!photo) return response(null, 404)
      return response(head ? null : Uint8Array.from(photo), 200, {
        'Content-Type': 'image/jpeg', 'Cache-Control': 'public, max-age=300',
      })
    }
    if (path === '/admin' && env.ADMIN_URL) {
      let target
      try { target = new URL(env.ADMIN_URL) } catch { return response(null, 503) }
      if (target.protocol !== 'https:' || target.username || target.password) return response(null, 503)
      return response(null, 303, { Location: target.href, 'Cache-Control': 'no-store' })
    }
    if (['/', '/plant-factory.jpg', '/favicon.svg', '/spectator.css', '/spectator.js', '/chart-scale.mjs'].includes(path)) {
      const asset = await env.ASSETS.fetch(request)
      return new Response(asset.body, { status: asset.status, headers: { ...Object.fromEntries(asset.headers), ...headers } })
    }
    return response(null, 404)
  },
}
