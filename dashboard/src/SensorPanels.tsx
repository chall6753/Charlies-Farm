import { useMemo, useState, type Ref } from 'react'
import { TrendPlot } from './TrendPlot'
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
    arrow: 'M4 12h15 M13 6l6 6-6 6',
  }
  return <svg width={size} height={size} viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="1.6" strokeLinecap="round" strokeLinejoin="round" aria-hidden="true"><path d={paths[name] ?? paths.wave} /></svg>
}

export function SensorCard({ reading, lagMs, missingValue = '—', staleAfterMs = 10000, onSelect, selected }: {
  reading: Reading; lagMs: number; missingValue?: string; staleAfterMs?: number
  onSelect?: () => void; selected?: boolean
}) {
  const age = reading.ageMs === null ? null : reading.ageMs + lagMs
  const quality = reading.quality === 'missing' ? 'missing' : (age ?? 0) > staleAfterMs ? 'stale' : reading.quality
  const icon = reading.id === 'ph' ? 'flask' : reading.id === 'ec' ? 'wave' : reading.id === 'humidity' ? 'drop' : 'temperature'
  const className = `sensor-card ${quality}`
  const qualityLabel = onSelect && age === null ? 'Awaiting report' : quality === 'valid' ? 'Fresh sample' : quality === 'missing' ? 'Sensor missing' : 'Stale reading'
  const content = <>
    <span className="sensor-heading"><span>{reading.name}</span><Icon name={icon} /></span>
    <span className="sensor-value">{reading.value === null ? missingValue : reading.value.toLocaleString(undefined, { minimumFractionDigits: reading.id === 'ec' ? 0 : 1, maximumFractionDigits: reading.id === 'ph' ? 2 : reading.id === 'ec' ? 0 : 1 })}{reading.value !== null && <span>{' '}{reading.unit}</span>}</span>
    <span className="sensor-foot"><span className={`quality ${quality}`}>{qualityLabel}</span>{(!onSelect || age !== null) && <span>{age === null ? 'No sample' : `${Math.floor(age / 1000)}s ago`}</span>}</span>
  </>
  return onSelect
    ? <button type="button" className={className} aria-controls="sensors" aria-pressed={selected} onClick={onSelect}>{content}</button>
    : <article className={className} aria-label={`${reading.name} reading`}>{content}</article>
}

/** Segments break at missing values; the chart never joins across a failed read. */
export function Trend({ history: allHistory, readings, source, saved = false, events, selection, headingRef }: {
  history: Point[]; readings: Reading[]; source?: 'esp32' | 'fixture'; saved?: boolean; events?: DoseEvent[]
  selection?: { metric: Reading['id']; onChange: (metric: Reading['id']) => void }
  headingRef?: Ref<HTMLHeadingElement>
}) {
  const device = source !== undefined
  const [defaultMetric, setDefaultMetric] = useState<Reading['id']>('ph')
  const metric = selection?.metric ?? defaultMetric
  const setMetric = selection?.onChange ?? setDefaultMetric
  const [selectedAt, setSelectedAt] = useState('')
  const reading = readings.find(r => r.id === metric)!
  const [hours, setHours] = useState(24)
  const lastAt = allHistory.length ? Date.parse(allHistory[allHistory.length - 1].at) : 0
  const windowStart = saved ? lastAt - hours * 3600000 : undefined
  const history = useMemo(() => windowStart === undefined ? allHistory : allHistory.filter(p => Date.parse(p.at) >= windowStart), [allHistory, windowStart])
  const valid = history.map(p => p[metric]).filter((v): v is number => v !== null)
  const low = valid.length ? Math.min(...valid) : 0
  const high = valid.length ? Math.max(...valid) : 1
  const firstAt = windowStart ?? (history.length ? Date.parse(history[0].at) : 0)
  // The log is newest first. Exclude the baseline and review-only updates.
  const markers = source === 'esp32' && metric === 'ec' && events && history.length >= 2
    ? events.filter((event, i) => !event.initial && events[i + 1] && events[i + 1].armed !== event.armed &&
        Date.parse(event.at) >= firstAt && Date.parse(event.at) <= lastAt)
    : []
  const selected = markers.find(event => event.at === selectedAt) ?? markers[0]
  const following = selected && history.find(p => p.ec !== null && Date.parse(p.at) > Date.parse(selected.at))
  const precision = metric === 'ec' ? 0 : metric === 'ph' ? 2 : 1
  return <section className="panel trend" id="sensors">
    <div className="panel-heading"><div>{!device && <p className="eyebrow">RESERVOIR INSIGHTS</p>}<h2 ref={headingRef} tabIndex={headingRef ? -1 : undefined}>Sensor trends</h2></div><label className="sr-only" htmlFor="trend-metric">Trend sensor</label><select id="trend-metric" value={metric} onChange={e => setMetric(e.target.value as Reading['id'])}>{readings.map(r => <option key={r.id} value={r.id}>{r.name}</option>)}</select></div>
    {saved && <div className="trend-window" role="group" aria-label="Chart time range">
      {[1, 6, 24].map(n => <button key={n} type="button" aria-pressed={n === hours} aria-label={`${n} ${n === 1 ? 'hour' : 'hours'}`} onClick={() => setHours(n)}>{n}h</button>)}
    </div>}
    {device ? <dl className="device-trend-stats" aria-label={`${reading.name} trend statistics`}>
      <div><dt>Observed low</dt><dd>{valid.length ? low.toFixed(precision) : '—'}{valid.length > 0 && <small> {reading.unit}</small>}</dd></div>
      <div><dt>Observed high</dt><dd>{valid.length ? high.toFixed(precision) : '—'}{valid.length > 0 && <small> {reading.unit}</small>}</dd></div>
      <div><dt>Valid samples</dt><dd>{valid.length.toLocaleString()}</dd></div>
    </dl> : <div className="trend-summary"><span className="line-key" />{reading.name}<span className="muted">{reading.unit} · synthetic data</span><span className="trend-range">{valid.length ? `${low.toFixed(precision)} – ${high.toFixed(precision)}` : 'No valid samples'}</span></div>}
    {device && (history.length < (saved ? 1 : 2) || (!valid.length && !markers.length)) ? <div className="device-chart-empty"><Icon name="wave" size={27} /><p className="trend-empty">{history.length >= (saved ? 1 : 2) ? 'No valid readings in this window.' : saved ? 'Waiting for a saved reading to plot a trend.' : 'Waiting for two sensor reports to plot a trend.'}</p></div> : <TrendPlot key={`${metric}-${hours}`} windowStart={windowStart} history={history} reading={reading} source={source}
      maxGap={saved ? 90000 : 15000} markers={markers} onMarker={setSelectedAt} />}
    {selected && <div className="dose-marker-detail">
      <label>Dosing event <select value={selected.at} onChange={e => setSelectedAt(e.target.value)}>
        {markers.map(event => <option key={event.at} value={event.at}>{event.armed ? '▲ Armed' : '▼ Disarmed'} · {activityTime(event.at)}</option>)}
      </select></label>
      <p>EC at observation: {selected.ec === null ? 'unavailable' : `${selected.ec} µS/cm`}.
        {' '}{following ? `Next plotted reading: ${following.ec} µS/cm at ${activityTime(following.at)}.` : 'Waiting for a later EC reading.'}</p>
    </div>}
    {events && source === 'esp32' && metric === 'ec' && history.length >= 2 && !markers.length &&
      <p className="panel-note">No recorded arm or disarm transitions in this chart window.</p>}
    {!device && <div className="mobile-chart-caption"><span>Range: {valid.length ? `${low.toFixed(precision)}–${high.toFixed(precision)} ${reading.unit}` : 'No valid values'}</span><span>{history.length ? `${shortClock(history[0].at)}–${shortClock(history[history.length - 1].at)}` : ''}</span></div>}
    <p className="panel-note">{saved ? `Last ${hours === 1 ? 'hour' : `${hours} hours`} ending at the latest saved report. Gaps indicate missing readings.` : device ? `${source === 'fixture' ? 'Simulated data · ' : ''}Up to 120 reports from this page session. The chart breaks when reports stop.` : 'Last 60 samples · starts with a synthetic two-minute baseline. EC units apply to this simulator only.'}</p>
  </section>
}

