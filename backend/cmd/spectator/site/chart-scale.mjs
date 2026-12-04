// Both dashboards use the same scale, in the unit actually displayed.
export function sensorAxis(unit, min, max) {
  const percentage = unit.startsWith('%')
  const ph = unit === 'pH'
  // Keep the default zoom appropriate to the sensor's displayed units. In
  // particular, live EC is reported in small "circuit units", while calibrated
  // EC is normally a four-digit µS/cm value.
  const minimumSpan = ph ? 0.4
    : percentage ? 10
      : unit === '°F' ? 4
        : unit === '°C' ? 2
          : unit === 'µS/cm' ? 4
            : 0.5
  const span = Math.max((max - min) * 1.16, minimumSpan)
  let low = (min + max - span) / 2
  let high = low + span
  // Keep the usual physical bounds, but always show an out-of-range sample.
  const floor = percentage || ph || !unit.startsWith('°') ? Math.min(0, min) : -Infinity
  const ceiling = percentage ? Math.max(100, max) : ph ? Math.max(14, max) : Infinity
  if (low < floor) { low = floor; high = low + span }
  if (high > ceiling) { high = ceiling; low = Math.max(floor, high - span) }
  const ideal = (high - low) / 4
  const magnitude = 10 ** Math.floor(Math.log10(ideal))
  const factors = unit === 'µS/cm' ? [1, 2, 5, 10] : [1, 2, 2.5, 5, 10]
  const step = factors.map(factor => factor * magnitude)
    .reduce((best, next) => Math.abs(Math.log(next / ideal)) < Math.abs(Math.log(best / ideal)) ? next : best)
  // Pick enough digits to represent the chosen interval exactly (for example,
  // 0.25 needs two places), then keep pH aligned with the two-place readout.
  let decimals = 0
  while (decimals < 6 && Math.abs(step * 10 ** decimals - Math.round(step * 10 ** decimals)) > 1e-8) decimals++
  if (ph) decimals = Math.max(2, decimals)
  const first = Math.floor(low / step + 1e-9)
  const last = Math.ceil(high / step - 1e-9)
  const ticks = []
  for (let i = first; i <= last; i++) {
    const value = Number((i * step).toFixed(decimals))
    if (value >= floor && value <= ceiling) ticks.push({
      value,
      label: value.toLocaleString(undefined, {
        minimumFractionDigits: ph ? 2 : 0,
        maximumFractionDigits: decimals,
      }),
    })
  }
  return { low: Math.max(floor, first * step), high: Math.min(ceiling, last * step), ticks }
}

const seconds = [1, 2, 5, 10, 15, 30, 60, 120, 300, 600, 900, 1800, 3600, 7200, 10800, 21600, 43200, 86400]
export function timeAxis(start, end, width) {
  if (end <= start || width <= 0) return []
  const slots = Math.max(2, Math.min(8, Math.floor(width / 82)))
  const ideal = (end - start) / slots
  const interval = (seconds.find(n => n * 1000 >= ideal) ?? 86400) * 1000
  const format = new Intl.DateTimeFormat(undefined, {
    hour: 'numeric', ...(interval < 3600000 ? { minute: '2-digit' } : {}),
    ...(interval < 60000 ? { second: '2-digit' } : {}),
    ...(new Date(start).getTimezoneOffset() !== new Date(end).getTimezoneOffset() ? { timeZoneName: 'short' } : {}),
  })
  const offset = new Date(start).getTimezoneOffset() * 60000
  const first = Math.ceil((start - offset) / interval) * interval + offset
  const ticks = []
  for (let at = first; at <= end; at += interval) ticks.push({ at, label: format.format(at) })
  // Very short bursts can fit between two whole seconds.
  if (!ticks.length) ticks.push({ at: start, label: format.format(start) })
  return ticks
}
