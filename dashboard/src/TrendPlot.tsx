import { useId, useMemo, useRef, useState, useEffect, type PointerEvent } from 'react'
import { sensorAxis, timeAxis } from '../../backend/cmd/spectator/site/chart-scale.mjs'
import { activityTime, type DoseEvent } from './DosingActivity'
import type { Point, Reading } from './api'

const chartTop = 30, chartBottom = 186
const fullClock = new Intl.DateTimeFormat(undefined, {
  month: 'short', day: 'numeric', hour: 'numeric', minute: '2-digit', second: '2-digit', timeZoneName: 'short',
})

export function TrendPlot({ history, reading, source, maxGap, markers, onMarker, windowStart }: {
  history: Point[]; reading: Reading; source?: 'esp32' | 'fixture'; maxGap: number
  markers: DoseEvent[]; onMarker: (at: string) => void; windowStart?: number
}) {
  const frame = useRef<HTMLDivElement>(null)
  const [width, setWidth] = useState(640)
  const [cursor, setCursor] = useState<number | null>(null)
  const gradient = useId()
  useEffect(() => {
    const observer = new ResizeObserver(([entry]) => {
      if (entry.contentRect.width > 0) setWidth(Math.round(entry.contentRect.width))
    })
    if (frame.current) observer.observe(frame.current)
    return () => observer.disconnect()
  }, [])

  const plot = useMemo(() => {
    const points = history.map(p => ({ time: Date.parse(p.at), value: p[reading.id] }))
    const values = points.map(p => p.value).filter((v): v is number => v !== null && Number.isFinite(v))
    const scale = sensorAxis(reading.unit, values.length ? Math.min(...values) : 0, values.length ? Math.max(...values) : 0)
    const left = Math.max(38, ...scale.ticks.map(t => 16 + t.label.length * 8))
    const right = width - 18
    const start = windowStart ?? points[0]?.time ?? 0, end = points.at(-1)?.time ?? start
    const x = (time: number) => left + (time - start) / Math.max(1, end - start) * (right - left)
    const y = (value: number) => chartBottom - (value - scale.low) / (scale.high - scale.low) * (chartBottom - chartTop)
    const segments: string[][] = []
    let run: string[] = []
    points.forEach(({ time, value }, i) => {
      if (value === null || (i > 0 && time - points[i - 1].time > maxGap)) run = []
      if (value === null || !Number.isFinite(value)) return
      if (!run.length) segments.push(run)
      run.push(`${x(time).toFixed(2)},${y(value).toFixed(2)}`)
    })
    return { points, left, right, start, end, x, y, scale, segments, ticks: timeAxis(start, end, right - left) }
  }, [history, reading.id, reading.unit, maxGap, width, windowStart])
  const { points, left, right, start, end, x, y } = plot
  const target = Math.min(end, Math.max(start, cursor ?? end))
  // Binary search keeps pointer inspection inexpensive over a full day's history.
  let lo = 0, hi = Math.max(0, points.length - 1)
  while (lo < hi) {
    const mid = Math.floor((lo + hi) / 2)
    if (points[mid].time < target) lo = mid + 1
    else hi = mid
  }
  const index = lo > 0 && target - points[lo - 1].time < points[lo].time - target ? lo - 1 : lo
  const nearest = points[index]
  const sample = nearest && Math.abs(nearest.time - target) <= maxGap / 2 ? nearest : undefined
  const at = sample?.time ?? target
  const digits = reading.id === 'ph' ? 2 : reading.id === 'ec' ? 0 : 1
  const valueText = sample?.value != null ? `${sample.value.toLocaleString(undefined, { maximumFractionDigits: digits })} ${reading.unit}` : sample ? 'Reading unavailable' : 'No report'
  const inspect = (event: PointerEvent<SVGSVGElement>) => {
    const bounds = event.currentTarget.getBoundingClientRect()
    const position = (event.clientX - bounds.left) / bounds.width * width
    setCursor(start + (Math.max(left, Math.min(right, position)) - left) / (right - left) * (end - start))
  }
  return <div className="trend-explorer" data-sensor={reading.id} ref={frame}>
    <svg className="chart" viewBox={`0 0 ${width} 225`} role="img"
      aria-label={`${reading.name} ${source === 'esp32' ? 'ESP32' : 'simulated'} trend in ${reading.unit}`}
      onPointerDown={inspect} onPointerMove={e => { if (e.pointerType === 'mouse' || e.buttons) inspect(e) }}>
      <defs><linearGradient id={gradient} x2="0" y2="1" gradientUnits="objectBoundingBox">
        <stop stopColor="var(--trace)" stopOpacity=".2" /><stop offset="1" stopColor="var(--trace)" stopOpacity="0" />
      </linearGradient></defs>
      <text x={left} y="17" className="axis-unit">{reading.unit}</text>
      {plot.scale.ticks.map(t => <g key={t.value} className="chart-tick">
        <line x1={left} x2={right} y1={y(t.value)} y2={y(t.value)} />
        {plot.segments.length > 0 && <text x={left - 9} y={y(t.value) + 4} textAnchor="end">{t.label}</text>}
      </g>)}
      {plot.ticks.map(t => <g key={t.at} className="time-tick">
        <line className="time-grid" x1={x(t.at)} x2={x(t.at)} y1={chartTop} y2={chartBottom} />
        <line x1={x(t.at)} x2={x(t.at)} y1={chartBottom} y2={chartBottom + 5} />
        <text x={x(t.at)} y="210" textAnchor={x(t.at) < 29 ? 'start' : x(t.at) > width - 37 ? 'end' : 'middle'}>{t.label}</text>
      </g>)}
      {plot.segments.map((run, i) => {
        const [firstX, firstY] = run[0].split(',')
        if (run.length === 1) return <circle key={i} className="sample-dot" cx={firstX} cy={firstY} r="2.6" />
        const lastX = run[run.length - 1].split(',')[0]
        return <g key={i}><polygon points={`${firstX},${chartBottom} ${run.join(' ')} ${lastX},${chartBottom}`} fill={`url(#${gradient})`} />
          <path className="sample-line" d={`M${run.join(' L')}`} fill="none" strokeLinecap="round" strokeLinejoin="round" /></g>
      })}
      {markers.map(event => {
        const pos = x(Date.parse(event.at))
        return <g key={event.at} data-dose-event={event.armed ? 'armed' : 'disarmed'} onClick={() => onMarker(event.at)} style={{cursor:'pointer'}}>
          <title>{event.armed ? 'Armed' : 'Disarmed'} · {activityTime(event.at)}</title>
          <line x1={pos} x2={pos} y1="24" y2={chartBottom} strokeDasharray={event.armed ? '5 3' : '2 3'} />
          <path d={event.armed ? 'M-5 0 L0 -8 L5 0 Z' : 'M-5 -8 L0 0 L5 -8 Z'} transform={`translate(${pos} 24)`} />
          <line x1={pos} x2={pos} y1="16" y2={chartBottom} stroke="transparent" strokeWidth="10" />
        </g>
      })}
      {points.length > 0 && <g className="inspection-guide" pointerEvents="none">
        {cursor !== null && <line x1={x(at)} x2={x(at)} y1={chartTop} y2={chartBottom} />}
        {sample?.value != null && <circle cx={x(at)} cy={y(sample.value)} r="4" />}
      </g>}
    </svg>
    {points.length > 0 && <>
      <input className="sr-only trend-scrubber" type="range" min="0" max={points.length - 1} value={index}
        aria-label={`Inspect ${reading.name} history`} aria-valuetext={`${valueText}, ${fullClock.format(at)}`}
        onChange={e => setCursor(points[e.target.valueAsNumber].time)} />
      <div className="trend-readout"><span>{cursor === null ? 'Latest in chart' : 'Selected reading'}</span>
        <strong>{valueText}</strong><time dateTime={new Date(at).toISOString()}>{fullClock.format(at)}</time>
        {cursor !== null && <button type="button" onClick={() => setCursor(null)}>Back to latest</button>}
      </div>
    </>}
  </div>
}
