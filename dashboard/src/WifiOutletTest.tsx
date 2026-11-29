import { useEffect, useState } from 'react'

const endpoint = '/api/v1/wifi-outlets'
const loads = [{ id: 1, name: 'Water heater' }, { id: 3, name: 'Grow light' }, { id: 4, name: 'Fan' }]
const statuses = {
  queued: 'Queued', sent: 'Sent to ESP32', acknowledged: 'Uno acknowledged',
  finished: 'Pulse ended', expired: 'Expired before dispatch',
  interrupted: 'Interrupted', cancelled: 'Stop requested',
}
type View = {
  online: boolean
  ready: boolean
  job: { id: string, outlet: number, status: keyof typeof statuses, acknowledged: boolean } | null
}

export default function WifiOutletTest() {
  const [view, setView] = useState<View>()
  const [connection, setConnection] = useState('Checking device…')
  const [sending, setSending] = useState(false)
  const [error, setError] = useState('')
  useEffect(() => {
    const controller = new AbortController()
    let timer: ReturnType<typeof setTimeout>
    async function refresh() {
      try {
        const response = await fetch(endpoint, {
          cache: 'no-store', signal: AbortSignal.any([controller.signal, AbortSignal.timeout(2000)]),
        })
        if (response.status === 404) {
          setView(undefined)
          setConnection('Wi-Fi outlet testing is disabled')
          return
        }
        if (!response.ok) throw new Error('Status unavailable')
        const data: View = await response.json()
        if (controller.signal.aborted) return
        setView(data)
        setConnection(data.online ? 'ESP32 online' : 'Waiting for the ESP32')
      } catch {
        if (controller.signal.aborted) return
        setView(undefined)
        setConnection('Status unavailable')
      }
      if (!controller.signal.aborted) timer = setTimeout(refresh, 500)
    }
    void refresh()
    return () => { controller.abort(); clearTimeout(timer) }
  }, [])

  async function request(outlet: number) {
    setSending(true)
    setError('')
    try {
      const response = await fetch(endpoint, {
        method: 'POST', headers: { 'Content-Type': 'application/json', 'X-Farm-Local': 'outlet-test' },
        body: JSON.stringify({ outlet }), signal: AbortSignal.timeout(2000),
      })
      const data = await response.json()
      if (!response.ok) throw new Error(data.error?.message ?? 'Request rejected')
      setView(data)
    } catch (err) {
      setError(err instanceof Error ? err.message : 'Request unavailable')
    } finally {
      setSending(false)
    }
  }

  const job = view?.job
  const active = job && ['queued', 'sent', 'acknowledged'].includes(job.status)
  return <main className="device-page"><a href="/?view=telemetry">← Device telemetry</a>
    <section className="panel" aria-labelledby="wifi-outlet-title">
      <div className="panel-heading"><div><h1 id="wifi-outlet-title">Wi-Fi outlet test</h1>
        <p>Local operator access · Dosing disabled</p></div><strong role="status">{connection}</strong></div>
      <p>Each button can switch a real appliance on for three seconds. Use only with the outlet ready for testing.</p>
      <div className="outlet-grid">{loads.map(({ id, name }) => <article className="outlet-card" key={id}>
        <h2>{name}</h2>
        <button type="button" aria-label={`Pulse ${name} for 3 seconds`}
          disabled={sending || !view?.ready} onClick={() => void request(id)}>Pulse outlet {id} for 3 s</button>
      </article>)}</div>
      {job && <p aria-live="polite">Outlet {job.outlet} · {statuses[job.status]} ·
        {job.acknowledged ? ' Uno acknowledged ON' : ' No Uno ON acknowledgment recorded'}</p>}
      <button type="button" onClick={() => void request(0)} disabled={sending || !active}>Stop test</button>
      {error && <p role="alert">{error}</p>}
      <p className="panel-note">Acknowledgment reports commanded state. Check the appliance for its actual response.</p>
    </section>
  </main>
}
