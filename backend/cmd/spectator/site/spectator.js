import { sensorAxis, timeAxis } from './chart-scale.mjs'

const tent = document.querySelector('#grow-tent')
const motionButton = document.querySelector('#flow-motion')
const reducedMotion = window.matchMedia('(prefers-reduced-motion: reduce)')
function setFlowMotion(running) {
  tent.classList.toggle('flowing', running)
  motionButton.textContent = running ? 'Pause motion' : 'Play motion'
  motionButton.title = running ? 'Pause the illustrated water flow' : 'Play the illustrated water flow'
}
setFlowMotion(!reducedMotion.matches)
motionButton.hidden = false
motionButton.addEventListener('click', () => setFlowMotion(!tent.classList.contains('flowing')))
reducedMotion.addEventListener('change', event => setFlowMotion(!event.matches))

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
const overviewReadings = document.querySelector('#overview-readings')
const dataMode = document.querySelector('#data-mode')
const statusText = document.querySelector('#updated')
const trend = document.querySelector('#trend')
const explanation = document.querySelector('#trend-explanation')
const summary = document.querySelector('#trend-summary')
const series = document.querySelector('#series')
const canvas = document.querySelector('#plot')
const explorer = document.querySelector('#history-explorer')
const cursor = document.querySelector('#history-cursor')
const sampleTime = document.querySelector('#sample-time')
const sampleValue = document.querySelector('#sample-value')
const adminLink = document.querySelector('#admin-link')
const photo = document.querySelector('#photo')
const growPhoto = document.querySelector('#grow-photo')
const photoDate = document.querySelector('#photo-date')
const photoInterval = document.querySelector('#photo-interval')
const photoPair = document.querySelector('#photo-pair')
const photoViewer = document.querySelector('#photo-viewer')
const viewerImage = document.querySelector('#viewer-image')
const viewerFrame = document.querySelector('.viewer-frame')
const viewerZoom = document.querySelector('#viewer-zoom')
const viewerEarlier = document.querySelector('#viewer-earlier')
const viewerLatest = document.querySelector('#viewer-latest')
const photoDateFormat = new Intl.DateTimeFormat(undefined, { timeZone: 'UTC', dateStyle: 'medium' })
let viewingEarlier = false
const earlierPhoto = document.querySelector('#earlier-photo')
const earlierDate = document.querySelector('#earlier-date')
function setViewerPhoto(earlier) {
  viewingEarlier = earlier && Boolean(earlierDate.dateTime)
  const image = viewingEarlier ? earlierPhoto : growPhoto
  const dateText = (viewingEarlier ? earlierDate : photoDate).textContent
  viewerImage.hidden = viewingEarlier && !pastTile.hidden
  viewerTile.hidden = !viewerImage.hidden
  if (!viewerTile.hidden) viewerTile.getContext('2d').drawImage(pastTile, 0, 0)
  else if (viewerImage.src !== image.src) viewerImage.src = image.src
  viewerImage.alt = 'Grow room on ' + dateText
  document.querySelector('#viewer-title').textContent = dateText
  document.querySelector('#viewer-choices').hidden = !earlierDate.dateTime
  viewerEarlier.setAttribute('aria-pressed', String(viewingEarlier))
  viewerLatest.setAttribute('aria-pressed', String(!viewingEarlier))
}
document.querySelector('#close-viewer').addEventListener('click', () => photoViewer.close())
viewerEarlier.addEventListener('click', () => setViewerPhoto(true))
viewerLatest.addEventListener('click', () => setViewerPhoto(false))
viewerZoom.addEventListener('click', () => {
  const zoomed = viewerFrame.classList.toggle('zoomed')
  viewerZoom.setAttribute('aria-pressed', String(zoomed))
  viewerFrame.scrollLeft = (viewerFrame.scrollWidth - viewerFrame.clientWidth) / 2
  viewerFrame.scrollTop = (viewerFrame.scrollHeight - viewerFrame.clientHeight) / 2
})
photoViewer.addEventListener('close', () => {
  viewerFrame.classList.remove('zoomed')
  viewerZoom.setAttribute('aria-pressed', 'false')
})

const formatUpdated = new Intl.DateTimeFormat(undefined, { dateStyle: 'medium', timeStyle: 'short' })
let selected = metrics[0]
let snapshot
let refreshing = false
let refreshTimer
let ageTimer

const zones = {
  air: { title: 'Grow air', description: 'Air temperature and humidity shape how quickly the lettuce leaves lose water.', group: airReadings, first: metrics[0] },
  reservoir: { title: 'Reservoir', description: 'All three rows share this water. Temperature, pH and conductivity describe the solution reaching their roots.', group: reservoirReadings, first: metrics[2] },
}
const zonePins = document.querySelectorAll('.sensor-pin')
const readMode = document.querySelector('#read-mode')
const tourMode = document.querySelector('#tour-mode')
const tourPanel = document.querySelector('#water-tour')
const tourBack = document.querySelector('#tour-back')
const tourNext = document.querySelector('#tour-next')
const tourStops = [
  {
    title: 'One pump, three feeds',
    story: 'Start in the tank below the rack. The pump lifts nutrient solution into the tubes on the left. Each lettuce row gets its own feed.',
    area: [167, 344, 79, 147],
  },
  {
    title: 'A stream under the leaves',
    story: 'Look through the front channel. A shallow stream carries water and dissolved nutrients past the roots. The space above it gives the roots access to air. Growers call this the nutrient film technique.',
    area: [370, 322, 185, 39],
  },
  {
    title: 'Back to the reservoir',
    story: 'At the right end, all three rows drain into the return pipe. Gravity carries the water back to the same tank, ready for another trip. This is where the farm measures pH, conductivity and water temperature.',
    area: [550, 337, 70, 117],
  },
]
let tourIndex = 0
function renderTour() {
  const stop = tourStops[tourIndex]
  document.querySelector('#tour-title').textContent = stop.title
  document.querySelector('#tour-story').textContent = stop.story
  document.querySelector('#tour-count').textContent = (tourIndex + 1) + ' / ' + tourStops.length
  for (const shape of tent.querySelectorAll('#tour-window-area, #tour-ring')) {
    for (const [i, attribute] of ['cx', 'cy', 'rx', 'ry'].entries()) shape.setAttribute(attribute, stop.area[i])
  }
  tourBack.disabled = tourIndex === 0
  const last = tourIndex === tourStops.length - 1
  tourNext.textContent = last ? 'See reservoir readings →' : 'Next stop →'
  document.querySelector('#tour-learn').hidden = !last
}
function setTour(open) {
  tent.classList.toggle('tour-open', open)
  tourPanel.hidden = !open
  document.querySelector('#factory-inspector').hidden = open
  readMode.setAttribute('aria-pressed', String(!open))
  tourMode.setAttribute('aria-pressed', String(open))
  for (const pin of zonePins) pin.hidden = open
  if (open) renderTour()
}
readMode.addEventListener('click', () => setTour(false))
tourMode.addEventListener('click', () => setTour(true))
tourBack.addEventListener('click', () => { tourIndex--; renderTour() })
tourNext.addEventListener('click', () => {
  if (tourIndex === tourStops.length - 1) {
    tourIndex = 0
    if (trend.hidden) showZone('reservoir')
    else selectMetric(zones.reservoir.first, true)
    document.querySelector('#zone-title').focus({ preventScroll: true })
    return
  }
  tourIndex++
  renderTour()
})
const pinValues = {
  airTemperatureC: document.querySelector('#air-pin-value'),
  waterTemperatureC: document.querySelector('#water-pin-value'),
}
function showZone(name) {
  if (!tourPanel.hidden) setTour(false)
  document.querySelector('#zone-title').textContent = zones[name].title
  document.querySelector('#zone-description').textContent = zones[name].description
  for (const [key, zone] of Object.entries(zones)) zone.group.hidden = key !== name
  for (const pin of zonePins) pin.setAttribute('aria-pressed', String(pin.dataset.zone === name))
}
for (const pin of zonePins) {
  pin.addEventListener('click', () => {
    const name = pin.dataset.zone
    if (pin.getAttribute('aria-pressed') === 'true') return
    if (trend.hidden) showZone(name)
    else selectMetric(zones[name].first, true)
  })
}

function makeReadingCard(metric, group, isOverview) {
  const card = document.createElement('button')
  card.type = 'button'
  card.setAttribute('aria-controls', 'trend')
  card.className = 'reading'
  card.dataset.sensor = metric.short
  card.setAttribute('aria-pressed', 'false')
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
  group.append(card)
  card.addEventListener('click', event => {
    selectMetric(metric, !isOverview)
    if (!isOverview) {
      if (event.detail === 0) document.querySelector('#trend-title').focus({ preventScroll: true })
      trend.scrollIntoView({ block: 'nearest' })
    }
  })
  return { card, value, unit }
}

const cards = new Map()
for (const [index, metric] of metrics.entries()) {
  const zone = index < 2 ? 'air' : 'reservoir'
  const views = [
    makeReadingCard(metric, overviewReadings, true),
    makeReadingCard(metric, zones[zone].group, false),
  ]
  const button = document.createElement('button')
  button.type = 'button'
  button.textContent = metric.short
  cards.set(metric.key, { views, zone, button })
  button.addEventListener('click', () => selectMetric(metric))
  series.append(button)
}

const display = (value, metric) => value.toLocaleString(undefined, {
  minimumFractionDigits: metric.digits, maximumFractionDigits: metric.digits,
})

let temperatureUnit = '°C'
try {
  if (localStorage.getItem('farm-temperature-unit') === '°F') temperatureUnit = '°F'
} catch { /* Storage is optional for visitors in private browsing. */ }

const unitButtons = document.querySelectorAll('.temperature-units button')
function markUnits() {
  for (const button of unitButtons) button.setAttribute('aria-pressed', String(button.dataset.unit === temperatureUnit))
}
markUnits()
for (const button of unitButtons) {
  button.addEventListener('click', () => {
    temperatureUnit = button.dataset.unit
    markUnits()
    try { localStorage.setItem('farm-temperature-unit', temperatureUnit) } catch { /* Keep the in-page preference. */ }
    const live = snapshot?.mode !== 'simulation'
    const current = !live || dataMode.dataset.state === 'current'
    renderReadings(current ? snapshot?.readings : null, live)
    drawTrend()
  })
}
function displayMetric(metric, live) {
  if (metric.unit === '°C') return { ...metric, unit: temperatureUnit }
  if (live && metric.key === 'ecMicrosiemensCm') return { ...metric, key: 'ecCircuitUnits', unit: 'circuit units', digits: 1 }
  return metric
}
function sampleValueFor(readings, metric) {
  const value = readings?.[metric.key]
  return metric.unit === '°F' && Number.isFinite(value) ? value * 9 / 5 + 32 : value
}

let liveHistory = []
let historyRequested = -Infinity
let loadingHistory = false
let historyError = false
let cursorTime = null
let windowStart = 0
let recordedPoints = []

cursor.addEventListener('input', () => {
  cursorTime = windowStart + cursor.valueAsNumber * 60_000
  drawTrend()
})

cursor.addEventListener('keydown', event => {
  if (!recordedPoints.length) return
  const at = cursorTime ?? recordedPoints.at(-1).time
  let next
  switch (event.key) {
    case 'ArrowLeft':
    case 'ArrowDown':
      next = recordedPoints.findLast(point => point.time < at) ?? recordedPoints[0]
      break
    case 'ArrowRight':
    case 'ArrowUp':
      next = recordedPoints.find(point => point.time > at) ?? recordedPoints.at(-1)
      break
    case 'Home': next = recordedPoints[0]; break
    case 'End': next = recordedPoints.at(-1); break
    default: return
  }
  event.preventDefault()
  cursorTime = next.time
  drawTrend()
})

async function refreshHistory() {
  // The Worker stores one trend sample per five-minute bucket.
  if (document.hidden || loadingHistory || performance.now() - historyRequested < 300_000) return
  historyRequested = performance.now()
  loadingHistory = true
  try {
    const result = await fetch('/api/spectator/history', { signal: AbortSignal.timeout(6000) })
    if (!result.ok) throw new Error('History unavailable')
    const samples = await result.json()
    if (!Array.isArray(samples)) throw new Error('Invalid history')
    liveHistory = samples
    historyError = false
  } catch {
    historyError = true
  } finally {
    loadingHistory = false
    drawTrend()
  }
}

function selectMetric(metric, syncTent = false) {
  if (selected !== metric) cursorTime = null
  selected = metric
  if (syncTent) showZone(cards.get(metric.key).zone)
  trend.hidden = false
  if (snapshot?.mode === 'live') void refreshHistory()
  drawTrend()
}

function drawTrend() {
  if (trend.hidden) return
  explanation.textContent = selected.explanation
  for (const [key, { button, views }] of cards) {
    for (const control of [button, ...views.map(view => view.card)]) {
      control.setAttribute('aria-pressed', String(key === selected.key))
    }
  }
  if (!snapshot) return
  const live = snapshot.mode === 'live'
  const metric = displayMetric(selected, live)
  const end = live ? Date.now() : Date.parse(snapshot.updatedAt)
  const start = end - 86_400_000
  const samples = (live ? liveHistory : snapshot.history).map(s => ({
    time: Date.parse(s.at), value: sampleValueFor(s.readings, metric),
  })).filter(p => p.time >= start && p.time <= end)
  const points = samples.filter(p => Number.isFinite(p.value))
  const values = points.map(p => p.value)
  recordedPoints = points
  windowStart = start
  explorer.hidden = !values.length
  if (!values.length) {
    const message = loadingHistory ? 'Loading history…' : historyError ? 'History temporarily unavailable.' : 'No readings in the last 24 hours.'
    summary.textContent = metric.label + ' · ' + message
    return
  }
  const min = Math.min(...values)
  const max = Math.max(...values)
  const scale = sensorAxis(metric.unit, min, max)
  explorer.dataset.sensor = selected.short
  summary.textContent = `${metric.label} · 24-hour range ${display(min, metric)}–${display(max, metric)} ${metric.unit}`
  if (live && historyError) summary.textContent += ' · Showing last loaded history'
  canvas.setAttribute('aria-label', summary.textContent)

  const { width, height } = canvas.getBoundingClientRect()
  const ratio = window.devicePixelRatio || 1
  canvas.width = Math.round(width * ratio)
  canvas.height = Math.round(height * ratio)
  const ctx = canvas.getContext('2d')
  ctx.scale(ratio, ratio)
  ctx.font = '12px "Segoe UI", sans-serif'
  const left = Math.max(37, ...scale.ticks.map(t => Math.ceil(ctx.measureText(t.label).width) + 15))
  const right = width - 18, top = 30, bottom = height - 30
  cursor.style.left = left + 'px'
  cursor.style.width = (right - left) + 'px'
  const xAt = time => left + (time - start) / (end - start) * (right - left)
  const yAt = value => bottom - (value - scale.low) * (bottom - top) / (scale.high - scale.low)
  ctx.fillStyle = '#e0ebe4'
  ctx.fillText(metric.unit, left, 16)
  const timeTicks = timeAxis(start, end, right - left)
  ctx.save()
  ctx.strokeStyle = '#335956'
  ctx.lineWidth = 1
  ctx.setLineDash([2, 4])
  for (const tick of timeTicks) {
    const x = xAt(tick.at)
    ctx.beginPath()
    ctx.moveTo(x, top)
    ctx.lineTo(x, bottom)
    ctx.stroke()
  }
  ctx.restore()
  ctx.textAlign = 'right'
  ctx.textBaseline = 'middle'
  ctx.strokeStyle = '#456864'
  for (const tick of scale.ticks) {
    const y = yAt(tick.value)
    ctx.fillText(tick.label, left - 9, y)
    ctx.beginPath()
    ctx.moveTo(left, y)
    ctx.lineTo(right, y)
    ctx.stroke()
  }
  ctx.textBaseline = 'top'
  for (const tick of timeTicks) {
    const x = xAt(tick.at)
    const halfLabel = ctx.measureText(tick.label).width / 2 + 3
    ctx.textAlign = 'center'
    ctx.fillText(tick.label, Math.max(halfLabel, Math.min(width - halfLabel, x)), bottom + 9)
    ctx.beginPath()
    ctx.moveTo(x, bottom)
    ctx.lineTo(x, bottom + 4)
    ctx.stroke()
  }
  const color = getComputedStyle(explorer).getPropertyValue('--series-ink').trim()
  const wash = ctx.createLinearGradient(0, top, 0, bottom)
  wash.addColorStop(0, color + '30')
  wash.addColorStop(1, color + '04')
  const maxGap = live ? 9 * 60_000 : 3_600_000
  let run = []
  function paintRun() {
    if (!run.length) return
    const first = run[0], last = run.at(-1)
    ctx.beginPath()
    ctx.moveTo(first.x, first.y)
    for (const point of run.slice(1)) ctx.lineTo(point.x, point.y)
    ctx.strokeStyle = color
    ctx.lineWidth = 2.25
    ctx.lineJoin = 'round'
    if (run.length === 1) {
      ctx.beginPath()
      ctx.arc(first.x, first.y, 2.7, 0, Math.PI * 2)
      ctx.fillStyle = color
    } else {
      ctx.stroke()
      ctx.lineTo(last.x, bottom)
      ctx.lineTo(first.x, bottom)
      ctx.closePath()
      ctx.fillStyle = wash
    }
    ctx.fill()
    run = []
  }
  samples.forEach(({ time, value }, i) => {
    if (!Number.isFinite(value) || (i && time - samples[i - 1].time > maxGap)) paintRun()
    if (Number.isFinite(value)) run.push({ x: xAt(time), y: yAt(value) })
  })
  paintRun()

  // Snap to the nearest recorded reading within half a sampling interval.
  // During a longer gap, keep the cursor where the visitor placed it.
  const target = Math.max(start, Math.min(cursorTime ?? points.at(-1).time, end))
  const nearest = samples.reduce((best, point) =>
    Math.abs(point.time - target) < Math.abs(best.time - target) ? point : best)
  const hasSample = Number.isFinite(nearest.value) && Math.abs(nearest.time - target) <= (live ? 150_000 : 1_800_000)
  const at = hasSample ? nearest.time : target
  const x = xAt(at)
  ctx.strokeStyle = '#9dbfb1'
  ctx.lineWidth = 1
  ctx.setLineDash([3, 4])
  ctx.beginPath()
  ctx.moveTo(x, top)
  ctx.lineTo(x, bottom)
  ctx.stroke()
  ctx.setLineDash([])
  if (hasSample) {
    ctx.beginPath()
    ctx.arc(x, yAt(nearest.value), 4.5, 0, Math.PI * 2)
    ctx.fillStyle = color
    ctx.fill()
    ctx.strokeStyle = '#fff'
    ctx.lineWidth = 2
    ctx.stroke()
  }
  sampleValue.textContent = hasSample ? display(nearest.value, metric) + ' ' + metric.unit : 'No recorded reading'
  sampleTime.textContent = formatUpdated.format(at)
  sampleTime.dateTime = new Date(at).toISOString()
  cursor.value = String(Math.round((target - start) / 60_000))
  cursor.setAttribute('aria-valuetext', sampleValue.textContent + ', ' + sampleTime.textContent)
}

function renderReadings(sample, live) {
  for (const metric of metrics) {
    const shown = displayMetric(metric, live)
    const reading = sampleValueFor(sample, shown)
    const available = Number.isFinite(reading)
    const label = available ? display(reading, shown) : 'Unavailable'
    for (const { value, unit } of cards.get(metric.key).views) {
      value.textContent = label
      value.classList.toggle('missing', !available)
      unit.textContent = available ? shown.unit : ''
    }
    if (pinValues[metric.key]) {
      pinValues[metric.key].textContent = available ? label + ' ' + shown.unit : 'Unavailable'
    }
  }
}

const beforeCard = document.querySelector('#before-card')
const afterCard = document.querySelector('#after-card')
const pastTile = document.querySelector('#past-tile')
const viewerTile = document.querySelector('#viewer-tile')
const period = document.querySelector('#photo-period')
const customPhoto = document.querySelector('#custom-photo')
const comparisonNote = document.querySelector('#comparison-note')
const both = document.querySelector('#photo-both')
const flip = document.querySelector('#photo-flip')
const journalFilm = document.querySelector('#journal-film')
let photoMode = 'both'
let weeklyPhoto, plantingDate, availableDates = []
let comparisonVersion = 0

function showComparison(mode) {
  const paired = Boolean(earlierDate.dateTime)
  photoMode = paired ? mode : 'both'
  photoPair.classList.toggle('single', !paired || photoMode !== 'both')
  beforeCard.hidden = !paired || photoMode === 'latest'
  afterCard.hidden = photoMode === 'before'
  both.setAttribute('aria-pressed', String(photoMode === 'both'))
  flip.setAttribute('aria-pressed', String(photoMode !== 'both'))
  document.querySelector('#photo-hint').textContent = photoMode === 'both'
    ? 'Select a photo to enlarge it.' : 'Press Flip to switch dates. Select the photo to enlarge it.'
}

function applyEarlier(stamp, tile) {
  earlierDate.dateTime = stamp || ''
  earlierDate.textContent = stamp ? photoDateFormat.format(Date.parse(stamp)) : ''
  pastTile.hidden = !tile
  earlierPhoto.hidden = tile
  if (stamp && !tile) {
    const url = '/photo/earlier.jpg?date=' + stamp
    if (earlierPhoto.getAttribute('src') !== url) earlierPhoto.src = url
  }
  const days = (Date.parse(photoDate.dateTime) - Date.parse(stamp)) / 86_400_000
  photoInterval.textContent = stamp ? days + (days === 1 ? ' day' : ' days') + ' between photos' : 'Latest photo from the grow tent.'
  document.querySelector('#photo-mode').hidden = !stamp
  showComparison(photoMode)
  if (photoViewer.open) setViewerPhoto(viewingEarlier)
}

// A missing day is never relabeled. Prefer the older image on an equal distance.
async function compareDate() {
  const version = ++comparisonVersion
  const choice = period.value
  document.querySelector('#custom-choice').hidden = choice !== 'custom'
  comparisonNote.textContent = ''
  if (!availableDates.length) return applyEarlier(null, false)
  const target = choice === 'weekly' ? weeklyPhoto || availableDates[0]
    : choice === 'plant' ? plantingDate : choice === 'custom' ? customPhoto.value
    : new Date(Date.parse(photoDate.dateTime) - Number(choice) * 86_400_000).toISOString().slice(0, 10)
  const distance = d => Math.abs(Date.parse(d) - Date.parse(target))
  const stamp = choice === 'plant' ? availableDates.find(d => d >= target)
    : availableDates.reduce((best,d) => distance(d) < distance(best) ? d : best)
  const note = target === stamp ? '' : 'No photo on ' + photoDateFormat.format(Date.parse(target)) + '. Showing ' + photoDateFormat.format(Date.parse(stamp)) + '.'
  if (stamp === weeklyPhoto) {
    applyEarlier(stamp, false)
  } else {
    comparisonNote.textContent = 'Loading photo…'
    try {
      const sheet = await loadGrid()
      if (version !== comparisonVersion) return
      const i = frameDates.indexOf(stamp)
      if (i < 0) throw Error()
      pastTile.getContext('2d').drawImage(sheet, i % 4 * 640, Math.floor(i / 4) * 360, 640, 360, 0, 0, 640, 360)
      applyEarlier(stamp, true)
    } catch {
      if (version !== comparisonVersion) return
      applyEarlier(weeklyPhoto, false)
      comparisonNote.textContent = 'That photo is unavailable. Choose another date or try again.'
      return
    }
  }
  comparisonNote.textContent = note
}

function renderPhotos(latest, earlier) {
  const date = value => typeof value === 'string' && /^\d{4}-\d{2}-\d{2}$/.test(value) && Number.isFinite(Date.parse(value)) ? value : null
  const newest = date(latest)
  const previous = date(earlier)
  photo.hidden = !newest
  document.querySelector('#photo-jump').hidden = !newest
  if (!newest) {
    comparisonVersion++
    photoViewer.close()
    photoDate.dateTime = ''
    return
  }
  const weekly = previous && previous < newest ? previous : null
  const dates = [...new Set([...frameDates, weekly].filter(d => date(d) && d < newest))].sort()
  const plants = Array.isArray(snapshot?.tent) ? snapshot.tent.flat() : []
  const start = plants.map(p => date(p?.planted)).filter(Boolean).sort()[0]
  journalFilm.hidden = frameDates.length < 2
  if (photoDate.dateTime === newest && weeklyPhoto === weekly && plantingDate === start &&
      availableDates.join() === dates.join()) return
  weeklyPhoto = weekly
  plantingDate = start
  availableDates = dates
  photoDate.dateTime = newest
  photoDate.textContent = photoDateFormat.format(Date.parse(newest))
  const url = '/photo/latest.jpg?date=' + newest
  if (growPhoto.getAttribute('src') !== url) growPhoto.src = url
  document.querySelector('#photo-options').hidden = !dates.length
  const priorChoice = customPhoto.value
  customPhoto.replaceChildren(...dates.map(d => new Option(photoDateFormat.format(Date.parse(d)), d)))
  customPhoto.value = dates.includes(priorChoice) ? priorChoice : (weekly || dates[0] || '')
  const since = period.querySelector('[value="plant"]')
  since.disabled = !start || !dates.some(d => d >= start)
  if (period.value === 'plant' && since.disabled) period.value = 'weekly'
  void compareDate()
}

both.addEventListener('click', () => showComparison('both'))
flip.addEventListener('click', () => showComparison(photoMode === 'before' ? 'latest' : 'before'))
period.addEventListener('change', compareDate)
customPhoto.addEventListener('change', compareDate)
journalFilm.addEventListener('click', () => openFilm(0, 'Whole tent'))


for (const card of [beforeCard, afterCard]) {
  card.addEventListener('click', () => {
    setViewerPhoto(card === beforeCard)
    photoViewer.showModal()
  })
}

// One on-demand JPEG grid serves all plants. Each selection starts at its
// first available capture. Timer ticks and seeking never access the network.
const film = document.querySelector('#growth-film')
const watch = document.querySelector('#watch-growth')
const filmPlayer = document.querySelector('#film-player')
const filmStatus = document.querySelector('#film-status')
const seek = document.querySelector('#film-slider')
const toggle = document.querySelector('#film-toggle')
const zoom = document.querySelector('#film-zoom')
const frame = document.querySelector('#film-frame')
let frameDates = []
let firstFrame = 0
let grid, playTimer, gridRequest, loadingGrid
let filmSession = 0
let selectedFirst, selectedVariety

function pauseFilm() {
  clearInterval(playTimer)
  playTimer = undefined
  toggle.textContent = seek.value === seek.max ? 'Replay' : 'Play'
}

function showFrame(index) {
  const tile = firstFrame + index
  const label = photoDateFormat.format(Date.parse(frameDates[tile]))
  const close = zoom.getAttribute('aria-pressed') === 'true'
  const width = close ? 320 : 640
  const height = close ? 180 : 360
  frame.getContext('2d').drawImage(grid, tile % 4 * 640 + (close ? 160 : 0),
    Math.floor(tile / 4) * 360 + (close ? 126 : 0), width, height, 0, 0, 640, 360)
  seek.value = String(index)
  seek.setAttribute('aria-valuetext', label)
  document.querySelector('#film-date').textContent = label
  document.querySelector('#film-count').textContent = (index + 1) + ' of ' + (Number(seek.max) + 1)
  if (seek.value === seek.max) pauseFilm()
}

function playFilm() {
  if (seek.value === seek.max) showFrame(0)
  toggle.textContent = 'Pause'
  playTimer = setInterval(() => showFrame(Number(seek.value) + 1), 850)
}

function stopFilm() {
  pauseFilm()
  filmSession++
}

function configureFilm(dates, plant) {
  if (dates.join() !== frameDates.join()) {
    stopFilm()
    film.close()
    gridRequest?.abort()
    loadingGrid = undefined
    grid?.close()
    grid = undefined
    frameDates = dates
  }
  selectedFirst = dates.findIndex(date => date >= plant.planted)
  selectedVariety = plant.variety
  watch.hidden = selectedFirst < 0 || dates.length - selectedFirst < 2
  if (!watch.hidden) watch.textContent = 'Watch time-lapse · ' + (dates.length - selectedFirst) + ' photos'
}

async function loadGrid() {
  if (grid) return grid
  if (loadingGrid) return loadingGrid
  const controller = gridRequest = new AbortController()
  loadingGrid = fetch('/photo/timelapse.jpg', {
    signal: AbortSignal.any([controller.signal, AbortSignal.timeout(15000)]),
  }).then(async response => {
    if (!response.ok || response.headers.get('X-Frame-Dates') !== frameDates.join()) throw Error()
    const image = await createImageBitmap(await response.blob())
    if (controller.signal.aborted || image.width !== 2560 || image.height !== Math.ceil(frameDates.length / 4) * 360) {
      image.close()
      throw Error()
    }
    grid = image
    return grid
  }).finally(() => {
    if (gridRequest === controller) loadingGrid = undefined
  })
  return loadingGrid
}

watch.addEventListener('click', () => openFilm(selectedFirst, selectedVariety))
async function openFilm(start, title) {
  const session = ++filmSession
  firstFrame = start
  document.querySelector('#film-title').textContent = title + ' · Time-lapse'
  filmPlayer.hidden = true
  filmStatus.textContent = 'Loading daily photos…'
  film.showModal()
  try {
    await loadGrid()
    if (session !== filmSession || !film.open) return
    filmStatus.textContent = ''
    filmPlayer.hidden = false
    seek.max = String(frameDates.length - firstFrame - 1)
    showFrame(0)
    if (document.hidden || reducedMotion.matches) pauseFilm()
    else playFilm()
  } catch {
    if (session === filmSession) filmStatus.textContent = 'Photos unavailable. Close and try again after the next refresh.'
  }
}
toggle.addEventListener('click', () => playTimer ? pauseFilm() : playFilm())
seek.addEventListener('input', () => { pauseFilm(); showFrame(Number(seek.value)) })
zoom.addEventListener('click', () => {
  const closer = zoom.getAttribute('aria-pressed') !== 'true'
  zoom.setAttribute('aria-pressed', String(closer))
  zoom.textContent = closer ? 'Full view' : 'Zoom in'
  showFrame(Number(seek.value))
})
document.querySelector('#film-close').addEventListener('click', () => film.close())
film.addEventListener('close', stopFilm)
document.addEventListener('visibilitychange', () => { if (document.hidden) pauseFilm() })

// Calendar dates belong to the farm. Keep the day label stable worldwide.
const cropDate = new Intl.DateTimeFormat('en-US', {
  timeZone: 'UTC', month: 'short', day: 'numeric', year: 'numeric',
})
const bed = document.querySelector('#crop-bed')
let selectedSlot
let previousTent

// Both dates are farm calendar days. Subtracting UTC midnights avoids DST.
// Do not round a nearly complete growing period up to 100% a day early.
function harvestProgress(plant) {
  const days = (Date.parse(plant.harvest) - Date.parse(plant.planted)) / 86_400_000
  if (!Number.isInteger(days) || days < 1 || days > 730) return
  const remaining = days - plant.ageDays
  const percent = remaining <= 0 ? 100 : Math.min(99, Math.round(plant.ageDays * 100 / days))
  const count = Math.abs(remaining) + (Math.abs(remaining) === 1 ? ' day' : ' days')
  const label = remaining === 0 ? 'Estimated harvest today'
    : remaining < 0 ? count + ' past estimate' : count + ' left'
  return { days, elapsed: Math.min(plant.ageDays, days), percent, label }
}

function renderTent(tent, dates) {
  const slots = tent.flat()
  document.querySelector('#crop-count').textContent = slots.filter(Boolean).length + ' of ' + slots.length + ' planted'
  // Preserve focus and selection across the regular one-minute refresh.
  const key = JSON.stringify([tent, dates])
  if (key === previousTent) return
  previousTent = key
  const hadFocus = bed.contains(document.activeElement)
  const buttons = []
  function select({slot: button, plant, position, schedule}) {
    selectedSlot = position
    configureFilm(dates, plant)
    for (const {slot} of buttons) slot.setAttribute('aria-pressed', String(slot === button))
    document.querySelector('#crop-location').textContent = position
    document.querySelector('#crop-variety').textContent = plant.variety
    document.querySelector('#crop-age').textContent = plant.ageDays + (plant.ageDays === 1 ? ' day' : ' days')
    document.querySelector('#crop-harvest').textContent = cropDate.format(new Date(plant.harvest))
    document.querySelector('#crop-start').hidden = !schedule
    document.querySelector('#crop-schedule').hidden = !schedule
    if (schedule) {
      document.querySelector('#crop-planted').textContent = cropDate.format(new Date(plant.planted))
      document.querySelector('#crop-percent').textContent = schedule.percent + '%'
      document.querySelector('#crop-remaining').textContent = schedule.label
      const bar = document.querySelector('#crop-progress')
      bar.max = schedule.days
      bar.value = schedule.elapsed
      bar.setAttribute('aria-valuetext', schedule.percent + '%, ' + schedule.label)
    }
  }
  bed.replaceChildren(...tent.map((row, r) => {
    const line = document.createElement('div')
    const title = document.createElement('strong')
    const channel = document.createElement('div')
    line.className = 'crop-line'
    title.textContent = 'Row ' + (r + 1) + ' · ' + ['Back', 'Middle', 'Front'][r]
    channel.className = 'crop-channel'
    row.forEach((plant, i) => {
      const position = 'Row ' + (r + 1) + ' · Slot ' + (i + 1)
      const slot = document.createElement(plant ? 'button' : 'span')
      slot.className = 'crop-slot'
      slot.textContent = String(i + 1)
      if (plant) {
        slot.prepend(document.querySelector('#crop-icon').content.cloneNode(true))
        const label = document.createElement('span')
        label.textContent = plant.variety
        slot.append(label)
        slot.type = 'button'
        const schedule = harvestProgress(plant)
        if (schedule) {
          const bar = document.createElement('progress')
          bar.max = schedule.days
          bar.value = schedule.elapsed
          bar.setAttribute('aria-hidden', 'true')
          slot.append(bar)
          slot.setAttribute('aria-description', schedule.percent + '% to estimated harvest, ' + schedule.label)
        }
        slot.setAttribute('aria-label', position + ' · ' + plant.variety)
        slot.setAttribute('aria-controls', 'crop-details')
        const item = { slot, plant, position, schedule }
        slot.addEventListener('click', () => select(item))
        buttons.push(item)
      } else {
        slot.setAttribute('role', 'img')
        slot.setAttribute('aria-label', position + ' · Empty')
      }
      channel.append(slot)
    })
    line.append(title, channel)
    return line
  }))
  const current = buttons.find(item => item.position === selectedSlot) ?? buttons[0]
  select(current)
  if (hadFocus) current.slot.focus({ preventScroll: true })
}

// Reuse the public snapshot. Never request the operator journal. Display the
// previous publisher's counts without guessing which holes are occupied.
function renderCrops(rows, tent, dates = []) {
  const panel = document.querySelector('#growing')
  const counts = document.querySelector('#crop-rows')
  const hasMap = Boolean(tent?.flat().some(Boolean))
  panel.hidden = !hasMap && !rows?.some(row => Object.keys(row).length)
  document.querySelector('#crop-jump').hidden = panel.hidden
  document.querySelector('#crop-map').hidden = !hasMap
  counts.hidden = hasMap
  counts.replaceChildren()
  if (hasMap) return renderTent(tent, dates)
  configureFilm([], {})
  previousTent = undefined
  bed.replaceChildren()
  document.querySelector('#crop-count').textContent = ''
  if (panel.hidden) return
  counts.replaceChildren(...rows.map((row, index) => {
    const card = document.createElement('div')
    const title = document.createElement('strong')
    title.textContent = 'Row ' + (index + 1) + ' · ' + ['Back','Middle','Front'][index]
    card.append(title, Object.entries(row).map(([name, n]) => name + ' × ' + n).join('  ·  ') || 'No plantings recorded')
    return card
  }))
}

function setReadingStatus(state, label, detail, at) {
  if (state !== 'current') {
    renderCrops(null)
    if (snapshot?.mode === 'live') renderPhotos(snapshot.photoDate, snapshot.earlierPhotoDate)
  }
  dataMode.dataset.state = state
  if (dataMode.textContent !== label) dataMode.textContent = label
  statusText.textContent = detail
  statusText.title = at ? formatUpdated.format(new Date(at)) : ''
}

function ageOfReport(at, ageMs = Date.now() - Date.parse(at)) {
  const seconds = Math.max(0, Math.floor(ageMs / 1000))
  if (seconds < 5) return 'just now'
  if (seconds < 60) return seconds + 's ago'
  const minutes = Math.floor(seconds / 60)
  if (minutes < 60) return minutes + ' min ago'
  return formatUpdated.format(new Date(at))
}

// Keep the age label and the Worker's 90-second expiry accurate between
// requests. Use the server clock for expiry even if the visitor's clock is off.
function trackAge(at, headers) {
  const serverTime = Date.parse(headers.get('Date'))
  const cacheAge = Number(headers.get('Age'))
  const received = Number.isFinite(serverTime) && Number.isFinite(cacheAge)
    ? serverTime + cacheAge * 1000 : Date.now()
  const expires = performance.now() + 90_000 - (received - Date.parse(at))
  function update() {
    const remaining = expires - performance.now()
    const age = ageOfReport(at, 90_000 - remaining)
    if (remaining <= 0) {
      renderReadings(null, true)
      setReadingStatus('stale', 'Readings delayed', 'Last report ' + age, at)
      return
    }
    setReadingStatus('current', 'Live readings', 'Updated ' + age, at)
    if (!document.hidden) ageTimer = setTimeout(update, Math.min(5000, remaining))
  }
  update()
}

async function refresh() {
  if (document.hidden || refreshing) return
  refreshing = true
  try {
    const response = await fetch('/api/spectator', { signal: AbortSignal.timeout(5000) })
    if (!response.ok) throw new Error('Reading request failed')
    const next = await response.json()
    clearTimeout(ageTimer)
    const validReadings = sample => metrics.every(metric => Number.isFinite(sample?.[metric.key]))
    const validTime = value => typeof value === 'string' && Number.isFinite(Date.parse(value))
    if (next.mode === 'live') {
      if ((next.status === 'current' || next.status === 'stale') && !validTime(next.updatedAt)) {
        throw new Error('Unexpected report timestamp')
      }
      snapshot = next
      adminLink.hidden = next.adminAvailable !== true
      if (!trend.hidden) { void refreshHistory(); drawTrend() }
      renderReadings(next.status === 'current' ? next.readings : null, true)
      if (next.status === 'current') {
        renderCrops(next.crops, next.tent, next.frames)
        renderPhotos(next.photoDate, next.earlierPhotoDate)
        trackAge(next.updatedAt, response.headers)
      } else if (next.status === 'stale') {
        setReadingStatus('stale', 'Readings delayed', 'Last report ' + ageOfReport(next.updatedAt), next.updatedAt)
      } else {
        setReadingStatus(next.status, 'Waiting for readings', 'No current sensor report')
      }
      return
    }
    if (next.mode !== 'simulation' || !validTime(next.updatedAt) || !validReadings(next.readings) ||
        next.history?.length !== 25 || !next.history.every(sample => validTime(sample?.at) && validReadings(sample.readings))) {
      throw new Error('Unexpected snapshot')
    }
    snapshot = next
    renderPhotos(null, null)
    adminLink.hidden = true
    trend.hidden = false
    renderReadings(next.readings, false)
    setReadingStatus('simulation', 'Simulated data', 'Sample updated ' + ageOfReport(next.updatedAt), next.updatedAt)
    drawTrend()
  } catch {
    clearTimeout(ageTimer)
    if (snapshot?.mode === 'simulation') {
      setReadingStatus('unavailable', 'Simulated data', 'Refresh unavailable · last sample ' + ageOfReport(snapshot.updatedAt), snapshot.updatedAt)
    } else {
      renderReadings(null, true)
      setReadingStatus('unavailable', 'Readings unavailable', 'Waiting to reconnect')
    }
  } finally {
    refreshing = false
    if (!document.hidden) refreshTimer = setTimeout(refresh, 60_000)
  }
}

new ResizeObserver(drawTrend).observe(canvas)
document.addEventListener('visibilitychange', () => {
  clearTimeout(refreshTimer)
  clearTimeout(ageTimer)
  if (!document.hidden) void refresh()
})
void refresh()
