import { useEffect, useRef, useState } from 'react'
import type { components } from './api-schema'
import type { Point, Reading } from './api'
import FarmWorkspace from './FarmWorkspace'
import PumpHistory from './PumpHistory'
import DosingActivity, { useDosingActivity } from './DosingActivity'
import FarmOverviewStatus from './FarmOverviewStatus'
import { Icon, SensorCard, Trend } from './SensorPanels'
import './farm-overview.css'

type View = components['schemas']['DeviceView']
type Source = NonNullable<View['report']>['source']
type SavedSample = components['schemas']['TelemetrySample']
const fields = [
  ['ph', 'pH', 'pH'], ['ec', 'Conductivity', 'µS/cm'], ['water', 'Water temperature', '°C'],
  ['air', 'Air temperature', '°C'], ['humidity', 'Relative humidity', '% RH'],
] as const

/** Read-only device view. Poll serially so a slow response cannot overwrite a newer one. */
export default function DeviceTelemetry() {
  const activity = useDosingActivity()
  const [view, setView] = useState<View>()
  const [history, setHistory] = useState<{ source: Source; points: Point[] }>()
  const [failed, setFailed] = useState(false)
  const [saved, setSaved] = useState<Point[]>()
  const [historyFailed, setHistoryFailed] = useState(false)
  const [metric, setMetric] = useState<Reading['id']>('ph')
  const trendHeading = useRef<HTMLHeadingElement>(null)
  useEffect(() => {
    const controller = new AbortController()
    let timer: ReturnType<typeof setTimeout>
    async function poll() {
      try {
        const response = await fetch('/api/v1/telemetry', { cache: 'no-store',
          signal: AbortSignal.any([controller.signal, AbortSignal.timeout(4000)]) })
        if (!response.ok) throw new Error()
        const data: View = await response.json()
        if (controller.signal.aborted) return
        setView(data)
        setFailed(false)
        const { report, receivedAt } = data
        if (data.status === 'current' && report && receivedAt) {
          setHistory(old => {
            const points = old?.source === report.source ? old.points : []
            const last = points.at(-1)
            if (last && Date.parse(last.at) >= Date.parse(receivedAt)) return old
            return { source: report.source, points: [...points.slice(-119), { at: receivedAt, ...report.readings }] }
          })
        }
      } catch { if (!controller.signal.aborted) setFailed(true) }
      if (!controller.signal.aborted) timer = setTimeout(poll, 2000)
    }
    void poll()
    return () => { controller.abort(); clearTimeout(timer) }
  }, [])

  useEffect(() => {
    const controller = new AbortController()
    let timer: ReturnType<typeof setTimeout>
    async function loadHistory() {
      try {
        const response = await fetch('/api/v1/telemetry?history=24h', { cache: 'no-store',
          signal: AbortSignal.any([controller.signal, AbortSignal.timeout(4000)]) })
        if (controller.signal.aborted) return
        if (response.status === 404) return
        if (!response.ok) throw new Error()
        const samples: SavedSample[] = await response.json()
        if (controller.signal.aborted || !Array.isArray(samples)) return
        setSaved(samples.map(({ at, readings }) => ({ at, ...readings })))
        setHistoryFailed(false)
      } catch {
        if (!controller.signal.aborted) setHistoryFailed(true)
      } finally {
        if (!controller.signal.aborted) timer = setTimeout(loadHistory, 60000)
      }
    }
    void loadHistory()
    return () => { controller.abort(); clearTimeout(timer) }
  }, [])

  const report = view?.report
  const current = !failed && view?.status === 'current'
  const status = failed ? 'API unavailable' : !view ? 'Connecting' : {
    disabled: 'Receiver disabled', waiting: 'Waiting for first report', current: 'Receiving reports', stale: 'Stale report',
  }[view.status]
  const readings: Reading[] = fields.map(([id, name, unit]) => {
    const value = report?.readings[id] ?? null
    return { id, name, unit: id === 'ec' && report?.source === 'fixture' ? 'circuit units' : unit,
      value, quality: value === null ? 'missing' : current ? 'valid' : 'stale',
      sampledAt: view?.receivedAt ?? null,
      ageMs: view?.receivedAt ? Math.max(0, Date.now() - Date.parse(view.receivedAt)) : null }
  })

  const chartSource = report?.source ?? 'esp32'
  const savedEnabled = saved !== undefined && chartSource === 'esp32'
  const points = savedEnabled ? saved : history?.source === chartSource ? history.points : []

  return <FarmWorkspace view="telemetry" title="Farm overview" description="Select a reading to explore its history."
    status={<strong role="status" aria-label="Telemetry receiver" className={`tag ${current ? 'green' : failed || view?.status === 'stale' ? 'amber' : 'neutral'}`}>{status}</strong>}>
    <div className="farm-overview">
      {(failed || view?.status === 'stale') && <p className="alert warning">{report
        ? 'The last report is shown below. Check the ESP32 connection for fresh readings.'
        : 'Sensor reports are currently unavailable.'}</p>}
      <section className="sensor-grid" aria-label="Current device readings">
        <div className="report-meta">
          <h2>Sensor readings</h2>
          <div className="report-origin">
            <span>{report?.source === 'fixture' ? 'Simulated device report · Dosing disabled' : report ? 'ESP32 sensor report' : 'Awaiting ESP32 report'}</span>
            {view?.receivedAt && <span>Last received <time dateTime={view.receivedAt}>{new Date(view.receivedAt).toLocaleString([], { month: 'short', day: 'numeric', hour: 'numeric', minute: '2-digit', second: '2-digit' })}</time></span>}
          </div>
        </div>
        {readings.map(reading => <SensorCard key={reading.id} reading={reading} lagMs={0} missingValue="Unavailable" staleAfterMs={20000}
          selected={metric === reading.id} onSelect={() => {
            setMetric(reading.id)
            const heading = trendHeading.current
            if (heading && window.matchMedia('(max-width: 700px)').matches &&
                heading.getBoundingClientRect().bottom > window.innerHeight) {
              heading.focus({ preventScroll: true })
              heading.scrollIntoView({ block: 'start' })
            }
          }} />)}
      </section>
      {historyFailed && <p className="alert warning" role="alert">Saved sensor history could not refresh.</p>}
      <div className="insights-grid overview-insights">
        <Trend events={activity.events} history={points} readings={readings} source={chartSource} saved={savedEnabled}
          selection={{ metric, onChange: setMetric }} headingRef={trendHeading} />
        <div className="overview-side">
          <FarmOverviewStatus />
          <section className="panel overview-camera" aria-labelledby="overview-camera">
            <span className="overview-camera-icon"><Icon name="camera" size={22} /></span>
            <div><h2 id="overview-camera">Grow Camera</h2>
              <p className="subtitle">Private video on demand</p>
            </div>
            <a className="overview-link" href="/?view=camera&live=1">Open live view <Icon name="arrow" size={16} /></a>
          </section>
        </div>
      </div>
      <div className="overview-journals">
        <PumpHistory />
        <DosingActivity {...activity} />
      </div>
    </div>
  </FarmWorkspace>
}
