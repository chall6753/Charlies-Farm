const metrics = [
  { key: 'airTemperatureC', label: 'Air temperature', short: 'Air', unit: '°C', digits: 1 },
  { key: 'relativeHumidityPct', label: 'Relative humidity', short: 'Humidity', unit: '%', digits: 1 },
  { key: 'waterTemperatureC', label: 'Water temperature', short: 'Water', unit: '°C', digits: 1 },
  { key: 'ph', label: 'Reservoir pH', short: 'pH', unit: 'pH', digits: 2 },
  { key: 'ecMicrosiemensCm', label: 'Conductivity (EC)', short: 'EC', unit: 'µS/cm', digits: 0 },
]
const airReadings = document.querySelector('#air-readings')
const reservoirReadings = document.querySelector('#reservoir-readings')
const dataMode = document.querySelector('#data-mode')
const statusText = document.querySelector('#updated')
const trend = document.querySelector('#trend')
const summary = document.querySelector('#trend-summary')
const series = document.querySelector('#series')
const canvas = document.querySelector('#plot')
const adminLink = document.querySelector('#admin-link')
const photo = document.querySelector('#photo')
const growPhoto = document.querySelector('#grow-photo')
const photoDate = document.querySelector('#photo-date')
const photoTitle = document.querySelector('#photo-title')
const photoPair = document.querySelector('#photo-pair')
const earlierFigure = document.querySelector('#earlier-figure')
const earlierPhoto = document.querySelector('#earlier-photo')
const earlierDate = document.querySelector('#earlier-date')
const formatTime = new Intl.DateTimeFormat(undefined, { hour: 'numeric', minute: '2-digit' })
const formatUpdated = new Intl.DateTimeFormat(undefined, { dateStyle: 'medium', timeStyle: 'short' })
let selected = metrics[0]
let snapshot
let refreshing = false

const cards = new Map()
for (const metric of metrics) {
  const card = document.createElement('div')
  card.className = 'reading'
  const title = document.createElement('dt')
  title.textContent = metric.label
  const description = document.createElement('dd')
  const value = document.createElement('span')
  value.className = 'value'
  value.textContent = '—'
  const unit = document.createElement('span')
  unit.className = 'unit'
  unit.textContent = metric.unit
  description.append(value, unit)
  card.append(title, description)
  const group = ['airTemperatureC', 'relativeHumidityPct'].includes(metric.key) ? airReadings : reservoirReadings
  group.append(card)
  cards.set(metric.key, { value, unit })

  const button = document.createElement('button')
  button.type = 'button'
  button.textContent = metric.short
  button.setAttribute('aria-pressed', String(metric === selected))
  button.addEventListener('click', () => {
    series.querySelector('[aria-pressed="true"]').setAttribute('aria-pressed', 'false')
    button.setAttribute('aria-pressed', 'true')
    selected = metric
    drawTrend()
  })
  series.append(button)
}

const display = (value, metric) => value.toLocaleString(undefined, {
  minimumFractionDigits: metric.digits, maximumFractionDigits: metric.digits,
})

function drawTrend() {
  if (snapshot?.mode !== 'simulation') return
  const values = snapshot.history.map(sample => sample.readings[selected.key])
  const min = Math.min(...values)
  const max = Math.max(...values)
  const span = Math.max(max - min, 10 ** -selected.digits)
  const low = min - span * 0.15
  const high = max + span * 0.15
  summary.textContent = `${selected.label} · 24-hour range ${display(min, selected)}–${display(max, selected)} ${selected.unit}`
  canvas.setAttribute('aria-label', summary.textContent)

  const { width, height } = canvas.getBoundingClientRect()
  const ratio = window.devicePixelRatio || 1
  canvas.width = Math.round(width * ratio)
  canvas.height = Math.round(height * ratio)
  const ctx = canvas.getContext('2d')
  ctx.scale(ratio, ratio)
  const left = 54, right = width - 9, top = 9, bottom = height - 30
  const xAt = i => left + i * (right - left) / (values.length - 1)
  const yAt = value => bottom - (value - low) * (bottom - top) / (high - low)
  ctx.font = '12px "Segoe UI", sans-serif'
  ctx.fillStyle = '#53675a'
  ctx.strokeStyle = '#dce7d9'
  ctx.textAlign = 'right'
  ctx.textBaseline = 'middle'
  for (let i = 0; i <= 4; i++) {
    const value = high - i * (high - low) / 4
    const y = yAt(value)
    ctx.fillText(display(value, selected), left - 8, y)
    ctx.beginPath()
    ctx.moveTo(left, y)
    ctx.lineTo(right, y)
    ctx.stroke()
  }
  ctx.textBaseline = 'top'
  // Use the full history on every screen, with fewer labels on small screens.
  const ticks = width < 430 ? [0, 12, 24] : [0, 6, 12, 18, 24]
  for (const i of ticks) {
    ctx.textAlign = i === 0 ? 'left' : i === 24 ? 'right' : 'center'
    ctx.fillText(formatTime.format(new Date(snapshot.history[i].at)), xAt(i), bottom + 9)
  }

  const trace = () => values.forEach((value, i) => {
    if (i === 0) ctx.moveTo(xAt(i), yAt(value))
    else ctx.lineTo(xAt(i), yAt(value))
  })
  ctx.beginPath()
  trace()
  ctx.lineTo(right, bottom)
  ctx.lineTo(left, bottom)
  ctx.closePath()
  const fill = ctx.createLinearGradient(0, top, 0, bottom)
  fill.addColorStop(0, '#c9e1c7')
  fill.addColorStop(1, '#f4f8ed')
  ctx.fillStyle = fill
  ctx.fill()
  ctx.beginPath()
  trace()
  ctx.strokeStyle = '#32634a'
  ctx.lineWidth = 2.5
  ctx.lineJoin = 'round'
  ctx.stroke()
}

function renderReadings(sample, live) {
  for (const metric of metrics) {
    const ec = live && metric.key === 'ecMicrosiemensCm'
    const reading = sample?.[ec ? 'ecCircuitUnits' : metric.key]
    const { value, unit } = cards.get(metric.key)
    value.textContent = Number.isFinite(reading) ? display(reading, ec ? { digits: 1 } : metric) : 'Unavailable'
    value.classList.toggle('missing', !Number.isFinite(reading))
    unit.textContent = Number.isFinite(reading) ? (ec ? 'circuit units' : metric.unit) : ''
  }
}

function renderPhotos(latest, earlier) {
  const date = value => typeof value === 'string' && /^\d{4}-\d{2}-\d{2}$/.test(value) ? value : null
  const newest = date(latest)
  const previous = date(earlier)
  const comparison = Boolean(newest && previous && previous < newest)
  photo.hidden = !newest
  earlierFigure.hidden = !comparison
  photoPair.classList.toggle('has-comparison', comparison)
  photoTitle.textContent = comparison ? 'Grow photo comparison' : 'Latest grow photo'
  for (const [stamp, image, label, path] of [
    [newest, growPhoto, photoDate, '/photo/latest.jpg'],
    [comparison ? previous : null, earlierPhoto, earlierDate, '/photo/earlier.jpg'],
  ]) {
    if (stamp && label.dateTime !== stamp) {
      image.src = path + '?date=' + stamp
      label.dateTime = stamp
      label.textContent = stamp
    }
  }
}

async function refresh() {
  if (refreshing) return
  refreshing = true
  try {
    const response = await fetch('/api/spectator', { signal: AbortSignal.timeout(5000) })
    if (!response.ok) throw new Error('Reading request failed')
    const next = await response.json()
    const validReadings = sample => metrics.every(metric => Number.isFinite(sample?.[metric.key]))
    const validTime = value => typeof value === 'string' && Number.isFinite(Date.parse(value))
    if (next.mode === 'live') {
      const messages = {
        waiting: 'Waiting for the first ESP32 report',
        stale: 'ESP32 report is stale',
        unavailable: 'ESP32 readings temporarily unavailable',
      }
      if ((next.status === 'current' || next.status === 'stale') && !validTime(next.updatedAt)) {
        throw new Error('Unexpected report timestamp')
      }
      snapshot = next
      adminLink.hidden = next.adminAvailable !== true
      renderPhotos(next.photoDate, next.earlierPhotoDate)
      trend.hidden = true
      dataMode.dataset.state = next.status
      dataMode.textContent = next.status === 'current' ? 'Current readings' : 'ESP32 readings'
      renderReadings(next.status === 'current' ? next.readings : null, true)
      statusText.textContent = next.status === 'current'
        ? 'Report received ' + formatUpdated.format(new Date(next.updatedAt))
        : next.status === 'stale'
          ? 'Last report ' + formatUpdated.format(new Date(next.updatedAt)) + ' · readings stale'
          : (messages[next.status] ?? messages.unavailable)
      return
    }
    if (next.mode !== 'simulation' || !validTime(next.updatedAt) || !validReadings(next.readings) ||
        next.history?.length !== 25 || !next.history.every(sample => validTime(sample?.at) && validReadings(sample.readings))) {
      throw new Error('Unexpected snapshot')
    }
    snapshot = next
    renderPhotos(null, null)
    adminLink.hidden = true
    dataMode.dataset.state = 'simulation'
    trend.hidden = false
    dataMode.textContent = 'Simulated data'
    renderReadings(next.readings, false)
    statusText.textContent = 'Sample updated ' + formatUpdated.format(new Date(next.updatedAt))
    drawTrend()
  } catch {
    dataMode.dataset.state = 'unavailable'
    if (snapshot?.mode !== 'simulation') {
      dataMode.textContent = 'Readings'
      renderReadings(null, true)
    }
    statusText.textContent = snapshot?.mode === 'simulation'
      ? 'Refresh unavailable · last sample ' + formatUpdated.format(new Date(snapshot.updatedAt))
      : 'Readings temporarily unavailable'
  } finally {
    refreshing = false
  }
}

new ResizeObserver(drawTrend).observe(canvas)
void refresh()
setInterval(refresh, 15000)
