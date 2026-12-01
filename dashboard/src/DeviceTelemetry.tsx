import { useEffect, useState } from 'react'
import type { components } from './api-schema'
import type { Point, Reading } from './api'
import FarmWorkspace from './FarmWorkspace'
import PumpHistory from './PumpHistory'
import DosingActivity, { useDosingActivity } from './DosingActivity'
import FarmOverviewStatus from './FarmOverviewStatus'
import { Icon, SensorCard, Trend } from './SensorPanels'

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

  return <FarmWorkspace view="telemetry" title="Farm overview" description="Live ESP32 readings, reservoir trends, and automation status."
    status={<strong role="status" aria-label="Telemetry receiver" className={`tag ${current ? 'green' : failed || view?.status === 'stale' ? 'amber' : 'neutral'}`}>{status}</strong>}>
    {(failed || view?.status === 'stale') && <p className="alert warning">{report
      ? 'The last report is shown below. Check the ESP32 connection for fresh readings.'
      : 'Sensor reports are currently unavailable.'}</p>}
    <div className="report-meta">
      <span>{report?.source === 'fixture' ? 'Simulated device report · Dosing disabled' : report ? 'ESP32 sensor report' : 'Read-only sensor view'}</span>
      {view?.receivedAt && <span>Last received <time dateTime={view.receivedAt}>{new Date(view.receivedAt).toLocaleString()}</time></span>}
    </div>
    <section className="sensor-grid" aria-label="Current device readings">
      {readings.map(reading => <SensorCard key={reading.id} reading={reading} lagMs={0} missingValue="Unavailable" staleAfterMs={20000} />)}
    </section>
    {historyFailed && <p className="alert warning" role="alert">Saved sensor history could not refresh.</p>}
    <div className="insights-grid overview-insights">
      <Trend events={activity.events} history={points} readings={readings} source={chartSource} saved={savedEnabled} />
      <div className="overview-side">
        <FarmOverviewStatus />
        <section className="panel" aria-labelledby="overview-camera">
          <div className="panel-heading"><h2 id="overview-camera">Grow Camera</h2><Icon name="camera" /></div>
          <p className="subtitle">Live video from the grow tent.</p>
          <a className="button subtle" href="/?view=camera&live=1">Open live view</a>
        </section>
      </div>
    </div>
    <PumpHistory />
    <DosingActivity {...activity} />
  </FarmWorkspace>
}
