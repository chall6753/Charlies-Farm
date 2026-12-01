import { useState } from 'react'
import { activityTime, type DoseEvent } from './DosingActivity'
import type { Point, Reading } from './api'

const shortClock = (at: string) => new Date(at).toLocaleTimeString([], { hour: '2-digit', minute: '2-digit' })

export function Icon({ name, size = 20 }: { name: string; size?: number }) {
  const paths: Record<string, string> = {
    grid: 'M3 3h7v7H3z M14 3h7v7h-7z M3 14h7v7H3z M14 14h7v7h-7z',
    wave: 'M2 12c3-10 7 10 10 0s7 10 10 0 M2 18h20',
    camera: 'M3 7h4l2-3h6l2 3h4v13H3z M12 10a3.5 3.5 0 1 1 0 7 3.5 3.5 0 0 1 0-7z',
    plug: 'M8 3v5 M16 3v5 M6 8h12v3a6 6 0 0 1-12 0z M12 17v5',
    flask: 'M9 3h6 M10 3v6L4 19q-1 2 2 2h12q3 0 2-2L14 9V3 M8 14h8',
    clock: 'M12 3a9 9 0 1 0 0 18 9 9 0 0 0 0-18 M12 7v5l3 2',
    lock: 'M7 10V7a5 5 0 0 1 10 0v3 M5 10h14v11H5z M12 14v3',
    refresh: 'M20 7a9 9 0 1 0 1 9 M20 2v6h-6',
    leaf: 'M5 21C5 10 11 3 21 3c0 11-5 16-13 14 M5 21 15 10',
    temperature: 'M10 14V5a2 2 0 0 1 4 0v9a5 5 0 1 1-4 0 M12 9v9',
    drop: 'M12 2C9 7 4 11 4 15a8 8 0 0 0 16 0c0-4-5-8-8-13 M8 15q0 4 4 4',
    stop: 'M5 5h14v14H5z',
    check: 'm5 12 4 4L19 6',
  }
  return <svg width={size} height={size} viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="1.6" strokeLinecap="round" strokeLinejoin="round" aria-hidden="true"><path d={paths[name] ?? paths.wave} /></svg>
}

export function SensorCard({ reading, lagMs, missingValue = '—', staleAfterMs = 10000 }: {
  reading: Reading; lagMs: number; missingValue?: string; staleAfterMs?: number
}) {
  const age = reading.ageMs === null ? null : reading.ageMs + lagMs
  const quality = reading.quality === 'missing' ? 'missing' : (age ?? 0) > staleAfterMs ? 'stale' : reading.quality
  const icon = reading.id === 'ph' ? 'flask' : reading.id === 'ec' ? 'wave' : reading.id === 'humidity' ? 'drop' : 'temperature'
  return <article className={`sensor-card ${quality}`} aria-label={`${reading.name} reading`}>
    <div className="sensor-heading"><span>{reading.name}</span><Icon name={icon} /></div>
    <div className="sensor-value">{reading.value === null ? missingValue : reading.value.toLocaleString(undefined, { minimumFractionDigits: reading.id === 'ec' ? 0 : 1, maximumFractionDigits: reading.id === 'ph' ? 2 : reading.id === 'ec' ? 0 : 1 })}{reading.value !== null && <span>{' '}{reading.unit}</span>}</div>
    <div className="sensor-foot"><span className={`quality ${quality}`}>{quality === 'valid' ? 'Fresh sample' : quality === 'missing' ? 'Sensor missing' : 'Stale reading'}</span><span>{age === null ? 'No sample' : `${Math.floor(age / 1000)}s ago`}</span></div>
  </article>
}

/** Segments break at missing values; the chart never joins across a failed read. */
export function Trend({ history, readings, source, saved = false, events }: {
  history: Point[]; readings: Reading[]; source?: 'esp32' | 'fixture'; saved?: boolean; events?: DoseEvent[]
}) {
  const device = source !== undefined
  const [metric, setMetric] = useState<Reading['id']>('ph')
  const [selectedAt, setSelectedAt] = useState('')
  const reading = readings.find(r => r.id === metric)!
  const valid = history.map(p => p[metric]).filter((v): v is number => v !== null)
  const low = valid.length ? Math.min(...valid) : 0
  const high = valid.length ? Math.max(...valid) : 1
  const padding = Math.max((high - low) * .3, metric === 'ec' ? 10 : .03)
  const bottom = low - padding, top = high + padding
  const y = (value: number) => 185 - ((value - bottom) / (top - bottom)) * 155
  const firstAt = history.length ? Date.parse(history[0].at) : 0
  const lastAt = history.length ? Date.parse(history[history.length - 1].at) : 0
  const xAt = (at: number) => 55 + (at - firstAt) / Math.max(1, lastAt - firstAt) * 685
  // The log is newest first. Exclude the baseline and review-only updates.
  const markers = source === 'esp32' && metric === 'ec' && events && history.length >= 2
    ? events.filter((event, i) => !event.initial && events[i + 1] && events[i + 1].armed !== event.armed &&
        Date.parse(event.at) >= firstAt && Date.parse(event.at) <= lastAt)
    : []
  const selected = markers.find(event => event.at === selectedAt) ?? markers[0]
  const following = selected && history.find(p => p.ec !== null && Date.parse(p.at) > Date.parse(selected.at))
  const tickLabel = (at: string) => device && lastAt - firstAt < 120000
    ? new Date(at).toLocaleTimeString([], { hour: '2-digit', minute: '2-digit', second: '2-digit' })
    : shortClock(at)
  const x = (i: number) => 55 + (device
    ? (Date.parse(history[i].at) - firstAt) / Math.max(1, lastAt - firstAt)
    : i / Math.max(1, history.length - 1)) * 685
  const segments: string[] = []; let segment = ''
  history.forEach((p, i) => {
    const value = p[metric]
    const gap = device && i > 0 && Date.parse(p.at) - Date.parse(history[i - 1].at) > (saved ? 90000 : 15000)
    if (value === null || gap) { if (segment) segments.push(segment); segment = '' }
    if (value === null) return
    segment += `${segment ? ' L' : 'M'}${x(i).toFixed(1)},${y(value).toFixed(1)}`
  })
  if (segment) segments.push(segment)
  return <section className="panel trend" id="sensors">
    <div className="panel-heading"><div>{!device && <p className="eyebrow">RESERVOIR INSIGHTS</p>}<h2>Sensor trends</h2></div><label className="sr-only" htmlFor="trend-metric">Trend sensor</label><select id="trend-metric" value={metric} onChange={e => setMetric(e.target.value as Reading['id'])}>{readings.map(r => <option key={r.id} value={r.id}>{r.name}</option>)}</select></div>
    <div className="trend-summary"><span className="line-key" />{reading.name}<span className="muted">{reading.unit === reading.name && device ? '' : reading.unit}{source === 'esp32' ? '' : ' · synthetic data'}</span><span className="trend-range">{valid.length ? `${low.toFixed(metric === 'ec' ? 0 : 2)} – ${high.toFixed(metric === 'ec' ? 0 : 2)}` : 'No valid samples'}</span></div>
    {device && history.length < 2 ? <p className="trend-empty">{saved ? 'Waiting for two saved readings to plot a trend.' : 'Waiting for two sensor reports to plot a trend.'}</p> : <svg className="chart" viewBox="0 0 760 225" role="img" aria-label={`${reading.name} ${source === 'esp32' ? 'ESP32' : 'simulated'} trend in ${reading.unit}`}>
      <title>{source === 'esp32' ? `ESP32 ${reading.name} readings` : `Synthetic ${reading.name} readings. No hardware measurements.`}</title>
      {[0, .5, 1].map(f => <g key={f}><line x1="55" x2="740" y1={30 + 155 * f} y2={30 + 155 * f} stroke="#e6ece8" strokeDasharray="4 5" /><text x="44" y={35 + 155 * f} textAnchor="end">{(top - (top - bottom) * f).toFixed(metric === 'ec' ? 0 : 2)}</text></g>)}
      {markers.map(event => {
        const x = xAt(Date.parse(event.at))
        const color = event.armed ? '#2456a2' : '#a44515'
        return <g key={event.at} data-dose-event={event.armed ? 'armed' : 'disarmed'} onClick={() => setSelectedAt(event.at)} style={{cursor:'pointer'}}>
          <title>{event.armed ? 'Armed' : 'Disarmed'} · {activityTime(event.at)}</title>
          <line x1={x} x2={x} y1="22" y2="186" stroke={color} strokeDasharray={event.armed ? '5 3' : '2 3'} />
          <path d={event.armed ? 'M-5 0 L0 -8 L5 0 Z' : 'M-5 -8 L0 0 L5 -8 Z'} transform={`translate(${x} 22)`} fill={color} />
          <line x1={x} x2={x} y1="14" y2="186" stroke="transparent" strokeWidth="10" />
        </g>
      })}
      {segments.map((d, i) => {
        if (device && !d.includes(' L')) {
          const [cx, cy] = d.slice(1).split(',')
          return <circle key={i} cx={cx} cy={cy} r="3" fill="#367e63" />
        }
        return <path key={i} d={d} fill="none" stroke="#367e63" strokeWidth="3" strokeLinecap="round" strokeLinejoin="round" />
      })}
      {history.length > 0 && <><text x="55" y="217">{tickLabel(history[0].at)}</text><text x="398" y="217" textAnchor="middle">{tickLabel(device ? new Date((firstAt + lastAt) / 2).toISOString() : history[Math.floor(history.length / 2)].at)}</text><text x="740" y="217" textAnchor="end">{tickLabel(history[history.length - 1].at)}</text></>}
    </svg>}
    {selected && <div className="dose-marker-detail">
      <label>Dosing event <select value={selected.at} onChange={e => setSelectedAt(e.target.value)}>
        {markers.map(event => <option key={event.at} value={event.at}>{event.armed ? '▲ Armed' : '▼ Disarmed'} · {activityTime(event.at)}</option>)}
      </select></label>
      <p>EC at observation: {selected.ec === null ? 'unavailable' : `${selected.ec} µS/cm`}.
        {' '}{following ? `Next plotted reading: ${following.ec} µS/cm at ${activityTime(following.at)}.` : 'Waiting for a later EC reading.'}</p>
    </div>}
    {events && source === 'esp32' && metric === 'ec' && history.length >= 2 && !markers.length &&
      <p className="panel-note">No recorded arm or disarm transitions in this chart window.</p>}
    <div className="mobile-chart-caption"><span>Range: {valid.length ? `${low.toFixed(metric === 'ec' ? 0 : 2)}–${high.toFixed(metric === 'ec' ? 0 : 2)} ${reading.unit}` : 'No valid values'}</span><span>{history.length ? `${tickLabel(history[0].at)}–${tickLabel(history[history.length - 1].at)}` : ''}</span></div>
    <p className="panel-note">{saved ? 'Last 24 hours · one saved reading per minute. Gaps indicate missing reports.' : device ? 'Up to 120 reports from this page session. The chart breaks when reports stop.' : 'Last 60 samples · starts with a synthetic two-minute baseline. EC units apply to this simulator only.'}</p>
  </section>
}

