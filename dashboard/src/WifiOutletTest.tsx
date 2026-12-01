import { useEffect, useState } from 'react'
import FarmWorkspace from './FarmWorkspace'
import { Icon } from './SensorPanels'

import { automationStatus, commandedOutlet, dosingStatus, endpoint, loads, statuses } from './outletStatus'
import type { OutletView } from './outletStatus'

export default function WifiOutletTest() {
  const [view, setView] = useState<OutletView>()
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
        const data: OutletView = await response.json()
        data.automationOnly = response.headers.get('X-Farm-Automation-Only') === 'true'
        data.signout = response.headers.get('X-Farm-Signout') === 'true'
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

  async function request(command: { outlet: number } | { automation: 'enable' | 'pause' } |
    { automation: 'arm-dosing'; circulationConfirmed: true }) {
    setSending(true)
    setError('')
    try {
      const response = await fetch(endpoint, {
        method: 'POST', headers: { 'Content-Type': 'application/json', 'X-Farm-Local': 'outlet-test' },
        body: JSON.stringify(command), signal: AbortSignal.timeout(2000),
      })
      const data = await response.json()
      if (!response.ok) throw new Error(data.error?.message ?? 'Request rejected')
      data.automationOnly = response.headers.get('X-Farm-Automation-Only') === 'true'
      data.signout = response.headers.get('X-Farm-Signout') === 'true'
      setView(data)
    } catch (err) {
      setError(err instanceof Error ? err.message : 'Request unavailable')
    } finally {
      setSending(false)
    }
  }

  const job = view?.job
  const active = job && ['queued', 'sent', 'acknowledged'].includes(job.status)
  const mode = view?.automationMode ?? (view?.automationOnly ? 'offline' : undefined)
  const autoJob = job && job.outlet >= 5 ? job : null
  function armDosing() {
    if (window.confirm('Confirm water is returning through the NFT channels, the probes are submerged, and the dosing lines feed the reservoir. Arm dosing now?')) {
      void request({ automation: 'arm-dosing', circulationConfirmed: true })
    }
  }
  const connectionStatus = <strong role="status" className={`tag ${view?.online ? 'green' : 'neutral'}`}>{connection}</strong>
  if (!view) return <FarmWorkspace view="wifi-outlets" title="Outlet controls"
    description="Manage automation on the farm controller." status={connectionStatus}>
    <section className="panel"><p>Controls are available when the controller status loads.</p>{error && <p role="alert">{error}</p>}</section>
  </FarmWorkspace>
  if (mode) {
    const dosing = dosingStatus(view)
    return <FarmWorkspace view="wifi-outlets" title="Outlet automation"
      description="Manage the heater, grow light, fan, and dosing from the farm controller." status={connectionStatus}>
      <div className="live-control-grid">
        <section className="panel" aria-labelledby="automation-title">
          <div className="panel-heading"><h2 id="automation-title">Climate and lighting</h2>
            <span className={`tag ${mode === 'running' ? 'green' : mode === 'clock-invalid' ? 'amber' : 'neutral'}`}>{automationStatus[mode]}</span>
          </div>
          <div className="outlet-grid live-outlets">{loads.map(({ id, name, icon }) => {
            const on = commandedOutlet(view, id)
            return <article className={`outlet-card${on ? ' active' : ''}`} key={id}>
              <div className="outlet-title"><span className="outlet-number"><Icon name={icon} /></span>
                <h3>{name}</h3>
              </div>
              <div className="outlet-map">Outlet {id}</div>
              <span className={`tag ${on ? 'green' : 'neutral'}`}>{on === undefined ? 'Unavailable' : on ? 'Commanded on' : 'Commanded off'}</span>
            </article>
          })}</div>
          <div className="control-actions">
            <button className="button primary" type="button" onClick={() => void request({ automation: 'enable' })}
              disabled={sending || mode !== 'paused' || !view.ready}>Enable automation</button>
            <button className="button stop" type="button" onClick={() => void request({ automation: 'pause' })}
              disabled={sending || !view.online || (mode === 'paused' && !active)}>Pause automation</button>
          </div>
          <p className="panel-note">Outlet states show the Uno commands. Pause also disarms dosing.</p>
        </section>
        <section className="panel dosing-status" aria-labelledby="live-dosing-title">
          <div className="panel-heading"><h2 id="live-dosing-title">Dosing</h2>
            <span className={`tag ${(view.dosingReview || view.dosingWaitingForEc) && view.online ? 'amber' : view.dosingArmed && view.online ? 'green' : 'neutral'}`}>{dosing}</span>
          </div>
          {view.online && view.dosingReview && <p className="alert warning">Delivery is uncertain. Check the pump and dose journal before rearming.</p>}
          {view.online && !view.dosingReview && <p className="subtitle">{view.dosingWaitingForEc
            ? 'New doses are on hold until a fresh EC reading passes the next dosing check.'
            : view.dosingArmed
              ? 'The ESP32 checks for a correction every five minutes.'
              : 'Confirm circulation before arming automatic dosing.'}</p>}
          <button className="button subtle" type="button" onClick={armDosing}
            disabled={sending || !view.online || mode !== 'running' || !view.ready || !view.dosingReady || view.dosingReview}>Arm dosing</button>
        </section>
      </div>
      {autoJob && <p className="panel-note" aria-live="polite">{autoJob.outlet === 5 ? 'Enable' : autoJob.outlet === 7 ? 'Arm dosing' : 'Pause'} · {
        autoJob.status === 'finished' ? 'Confirmed by ESP32' : statuses[autoJob.status]
      }</p>}
      {error && <p role="alert" className="alert error">{error}</p>}
      {view.signout && <form action="/sign-out" method="post"><button className="button subtle" type="submit">Sign out</button></form>}
    </FarmWorkspace>
  }
  return <FarmWorkspace view="wifi-outlets" title="Wi-Fi outlet test" description="Local operator access · Dosing disabled" status={connectionStatus}>
    <section className="panel" aria-labelledby="wifi-outlet-title">
      <h2 id="wifi-outlet-title">Test outlets</h2>
      <p>Each button can switch a real appliance on for three seconds. Use only with the outlet ready for testing.</p>
      <div className="outlet-grid live-outlets">{loads.map(({ id, name }) => <article className="outlet-card" key={id}>
        <h2>{name}</h2>
        <button className="button test" type="button" aria-label={`Pulse ${name} for 3 seconds`}
          disabled={sending || !view?.ready} onClick={() => void request({ outlet: id })}>Pulse outlet {id} for 3 s</button>
      </article>)}</div>
      {job && <p aria-live="polite">Outlet {job.outlet} · {statuses[job.status]} ·
        {job.acknowledged ? ' Uno acknowledged ON' : ' No Uno ON acknowledgment recorded'}</p>}
      <button className="button stop" type="button" onClick={() => void request({ outlet: 0 })} disabled={sending || !active}>Stop test</button>
      {error && <p role="alert">{error}</p>}
      <p className="panel-note">Acknowledgment reports commanded state. Check the appliance for its actual response.</p>
    </section>
  </FarmWorkspace>
}
