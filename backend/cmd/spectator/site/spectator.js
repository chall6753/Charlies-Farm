const metrics = [
  {
    key: 'airTemperatureC', label: 'Air temperature', short: 'Air', unit: '°C', digits: 1,
    explanation: 'Lettuce grows best in cool air. Prolonged heat can trigger flowering, which can make the leaves taste bitter.',
  },
  {
    key: 'relativeHumidityPct', label: 'Relative humidity', short: 'Humidity', unit: '%', digits: 1,
    explanation: 'Humidity tells us how much moisture is in the air. In drier air, lettuce leaves tend to lose water faster.',
  },
  {
    key: 'waterTemperatureC', label: 'Water temperature', short: 'Water', unit: '°C', digits: 1,
    explanation: 'This is the temperature of the water around the roots. Warmer water can hold less of the oxygen lettuce roots need.',
  },
  {
    key: 'ph', label: 'Reservoir pH', short: 'pH', unit: 'pH', digits: 2,
    explanation: 'pH tells us how acidic the reservoir water is. If it gets too acidic or too alkaline, lettuce roots have trouble taking up some nutrients.',
  },
  {
    key: 'ecMicrosiemensCm', label: 'Conductivity (EC)', short: 'EC', unit: 'µS/cm', digits: 0,
    explanation: 'EC measures how easily the water conducts electricity. A higher reading usually means more dissolved salts, including the nutrients that feed the lettuce.',
  },
]
const airReadings = document.querySelector('#air-readings')
const reservoirReadings = document.querySelector('#reservoir-readings')
const dataMode = document.querySelector('#data-mode')
const statusText = document.querySelector('#updated')
const trend = document.querySelector('#trend')
const explanation = document.querySelector('#trend-explanation')
const summary = document.querySelector('#trend-summary')
const series = document.querySelector('#series')
const canvas = document.querySelector('#plot')
const adminLink = document.querySelector('#admin-link')
const photo = document.querySelector('#photo')
const growPhoto = document.querySelector('#grow-photo')
const photoDate = document.querySelector('#photo-date')
const photoTitle = document.querySelector('#photo-title')
const photoPair = document.querySelector('#photo-pair')
const slider = document.querySelector('#photo-slider')
const showEarlier = document.querySelector('#show-earlier')
const showLatest = document.querySelector('#show-latest')
function setSplit(value) {
  slider.value = value
  photoPair.style.setProperty('--split', slider.value + '%')
  slider.setAttribute('aria-valuetext', slider.value + '% earlier photo visible')
}
slider.addEventListener('input', () => setSplit(slider.value))
showEarlier.addEventListener('click', () => setSplit(100))
showLatest.addEventListener('click', () => setSplit(0))
setSplit(50)
const earlierPhoto = document.querySelector('#earlier-photo')
const earlierDate = document.querySelector('#earlier-date')
const formatTime = new Intl.DateTimeFormat(undefined, { hour: 'numeric', minute: '2-digit' })
const formatUpdated = new Intl.DateTimeFormat(undefined, { dateStyle: 'medium', timeStyle: 'short' })
let selected = metrics[0]
let snapshot
let refreshing = false

const cards = new Map()
for (const metric of metrics) {
  const card = document.createElement('button')
  card.type = 'button'
  card.setAttribute('aria-controls', 'trend')
  card.className = 'reading'
  const title = document.createElement('span')
  title.textContent = metric.label
  const description = document.createElement('span')
  const value = document.createElement('span')
  value.className = 'value'
  value.textContent = '—'
  const unit = document.createElement('span')
  unit.className = 'unit'
  unit.textContent = metric.unit
  description.className = 'reading-number'
  description.append(value, unit)
  card.append(title, description)
  const group = ['airTemperatureC', 'relativeHumidityPct'].includes(metric.key) ? airReadings : reservoirReadings
  group.append(card)


  const button = document.createElement('button')
  button.type = 'button'
  button.textContent = metric.short
  cards.set(metric.key, { value, unit, card, button })
  button.addEventListener('click', () => selectMetric(metric))
  card.addEventListener('click', () => {
    selectMetric(metric)
    trend.scrollIntoView({ block: 'nearest' })
  })
  series.append(button)
}

const display = (value, metric) => value.toLocaleString(undefined, {
  minimumFractionDigits: metric.digits, maximumFractionDigits: metric.digits,
})

let liveHistory = []
let historyFetched = 0
let loadingHistory = false
let historyError = false

async function refreshHistory() {
  if (loadingHistory || Date.now() - historyFetched < 60_000) return
  loadingHistory = true
  try {
    const result = await fetch('/api/spectator/history', { signal: AbortSignal.timeout(6000) })
    if (!result.ok) throw new Error('History unavailable')
    const samples = await result.json()
    if (!Array.isArray(samples)) throw new Error('Invalid history')
    liveHistory = samples
    historyFetched = Date.now()
    historyError = false
  } catch {
    historyError = true
  } finally {
    loadingHistory = false
    drawTrend()
  }
}

function selectMetric(metric) {
  selected = metric
  trend.hidden = false
  if (snapshot?.mode === 'live') void refreshHistory()
  drawTrend()
}

function drawTrend() {
  if (trend.hidden) return
  explanation.textContent = selected.explanation
  if (!snapshot) return
  for (const [key, { button, card }] of cards) {
    for (const control of [button, card]) control.setAttribute('aria-pressed', String(key === selected.key))
  }
  const live = snapshot.mode === 'live'
  const metric = live && selected.key === 'ecMicrosiemensCm'
    ? { ...selected, key: 'ecCircuitUnits', unit: 'circuit units', digits: 1 } : selected
  const end = live ? Date.now() : Date.parse(snapshot.updatedAt)
  const start = end - 86_400_000
  const points = (live ? liveHistory : snapshot.history).map(s => ({
    time: Date.parse(s.at), value: s.readings?.[metric.key],
  })).filter(p => p.time >= start && p.time <= end && Number.isFinite(p.value))
  const values = points.map(p => p.value)
  canvas.hidden = !values.length
  if (!values.length) {
    const message = loadingHistory ? 'Loading history…' : historyError ? 'History temporarily unavailable.' : 'No readings in the last 24 hours.'
    summary.textContent = metric.label + ' · ' + message
    return
  }
  const min = Math.min(...values)
  const max = Math.max(...values)
  const span = Math.max(max - min, 10 ** -metric.digits)
  const low = min - span * 0.15
  const high = max + span * 0.15
  summary.textContent = `${metric.label} · 24-hour range ${display(min, metric)}–${display(max, metric)} ${metric.unit}`
  if (live && historyError) summary.textContent += ' · Showing last loaded history'
  canvas.setAttribute('aria-label', summary.textContent)

  const { width, height } = canvas.getBoundingClientRect()
  const ratio = window.devicePixelRatio || 1
  canvas.width = Math.round(width * ratio)
  canvas.height = Math.round(height * ratio)
  const ctx = canvas.getContext('2d')
  ctx.scale(ratio, ratio)
  const left = 54, right = width - 9, top = 9, bottom = height - 30
  const xAt = time => left + (time - start) / (end - start) * (right - left)
  const yAt = value => bottom - (value - low) * (bottom - top) / (high - low)
  ctx.font = '12px "Segoe UI", sans-serif'
  ctx.fillStyle = '#53675a'
  ctx.strokeStyle = '#dce7d9'
  ctx.textAlign = 'right'
  ctx.textBaseline = 'middle'
  for (let i = 0; i <= 4; i++) {
    const value = high - i * (high - low) / 4
    const y = yAt(value)
    ctx.fillText(display(value, metric), left - 8, y)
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
    const tick = start + i * 3_600_000
    ctx.fillText(formatTime.format(tick), xAt(tick), bottom + 9)
  }

  ctx.strokeStyle = ctx.fillStyle = '#32634a'
  ctx.lineWidth = 2.5
  const maxGap = live ? 9 * 60_000 : 3_600_000
  points.forEach(({ time, value }, i) => {
    const x = xAt(time), y = yAt(value)
    const previous = points[i - 1]
    ctx.beginPath()
    if (previous && time - previous.time <= maxGap) {
      ctx.moveTo(xAt(previous.time), yAt(previous.value))
      ctx.lineTo(x, y)
      ctx.stroke()
    } else {
      ctx.arc(x, y, 2, 0, Math.PI * 2)
      ctx.fill()
    }
  })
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
  for (const element of [earlierPhoto, slider, showLatest, document.querySelector('#earlier-caption'), document.querySelector('#photo-hint')]) {
    element.hidden = !comparison
  }
  document.querySelector('#latest-label').hidden = comparison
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
      if (!trend.hidden) { void refreshHistory(); drawTrend() }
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
