import { useEffect, useState } from 'react'
import type { components } from './api-schema'

type View = components['schemas']['DeviceView']
const fields = [
  ['ph','pH','pH'], ['ec','Conductivity','circuit units'], ['water','Water temperature','°C'],
  ['air','Air temperature','°C'], ['humidity','Relative humidity','% RH'],
] as const

/** Read-only device view. Poll serially so a slow response cannot overwrite a newer one. */
export default function DeviceTelemetry() {
  const [view, setView] = useState<View>()
  const [failed, setFailed] = useState(false)
  useEffect(() => {
    const controller = new AbortController()
    let timer: ReturnType<typeof setTimeout>
    async function poll() {
      try {
        const response = await fetch('/api/v1/telemetry', {cache:'no-store',
          signal:AbortSignal.any([controller.signal, AbortSignal.timeout(4000)])})
        if (!response.ok) throw new Error()
        const data: View = await response.json()
        if (!controller.signal.aborted) { setView(data); setFailed(false) }
      } catch { if (!controller.signal.aborted) setFailed(true) }
      if (!controller.signal.aborted) timer = setTimeout(poll, 2000)
    }
    void poll()
    return () => { controller.abort(); clearTimeout(timer) }
  }, [])
  const report = view?.report
  const status = failed ? 'API unavailable' : !view ? 'Connecting' : {
    disabled:'Receiver disabled', waiting:'Waiting for first report', current:'Receiving reports', stale:'Stale report'
  }[view.status]
  return <main className="device-page"><nav aria-label="Device views"><a href="/">← Simulator</a>{' · '}
    <a href="/?view=wifi-outlets">Wi-Fi outlet test</a></nav>
    <section className="panel" aria-labelledby="device-title">
      <div className="panel-heading"><div><h1 id="device-title">Device telemetry</h1>
        <p>Read-only · Dosing disabled</p></div><strong role="status">{status}</strong></div>
      {report && <><p>{report.source === 'fixture' ? 'Simulated device report' : 'ESP32 sensor report'} · Last received {new Date(view!.receivedAt!).toLocaleString()}</p>
        <div className="outlet-grid">{fields.map(([id,name,unit]) =>
          <article className="outlet-card" key={id}><h2>{name}</h2><strong>{report.readings[id] === null ? 'Unavailable' : report.readings[id] + ' ' + unit}</strong></article>
        )}</div><p className="panel-note">EC output units and calibration await bench verification.</p></>}
    </section></main>
}
