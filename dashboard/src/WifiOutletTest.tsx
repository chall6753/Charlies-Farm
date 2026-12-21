import { useEffect, useRef, useState } from 'react'
import FarmWorkspace from './FarmWorkspace'
import ControlSignal from './ControlSignal'
import { Icon } from './SensorPanels'
import './operator-controls.css'

import { automationStatus, dosingStatus, endpoint, loads, outletStatus, statuses } from './outletStatus'
import type { OutletView } from './outletStatus'

// The separate Wi-Fi bench firmware still accepts manual pulses on 1, 3 and 4.
const manualLoads = loads.map(load => load.id === 2 ? { ...load, id: 3, name: 'Reserved outlet' } : load)

export default function WifiOutletTest() {
  const [view, setView] = useState<OutletView>()
  const [connection, setConnection] = useState('Checking device…')
  const [sending, setSending] = useState(false)
  const [error, setError] = useState('')
  const revision = useRef(0)
  useEffect(() => {
    const controller = new AbortController()
    let timer: ReturnType<typeof setTimeout>
    async function refresh() {
      const sequence = revision.current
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
        if (!controller.signal.aborted && sequence === revision.current) {
          setView(data)
          setConnection(data.online ? 'ESP32 online' : 'Waiting for the ESP32')
        }
      } catch {
        if (controller.signal.aborted) return
        if (sequence === revision.current) {
          setView(undefined)
          setConnection('Status unavailable')
        }
      }
      if (!controller.signal.aborted) timer = setTimeout(refresh, 500)
    }
    void refresh()
    return () => { controller.abort(); clearTimeout(timer) }
  }, [])

  async function request(command: { outlet: number } | { automation: 'enable' | 'pause' } |
    { automation: 'arm-dosing'; circulationConfirmed: true }) {
    revision.current++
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
      revision.current++
      setView(data)
      setConnection(data.online ? 'ESP32 online' : 'Waiting for the ESP32')
    } catch (err) {
      const responseLost = err instanceof TypeError || (err instanceof Error && ['TimeoutError', 'AbortError'].includes(err.name))
      setError(responseLost
        ? 'Command response unavailable. The controller may have accepted it. Check its latest state before retrying.'
        : err instanceof Error ? err.message : 'Request unavailable')
    } finally {
      setSending(false)
    }
  }

  const job = view?.job
  const active = job && ['queued', 'sent', 'acknowledged'].includes(job.status)
  const reportedMode = view?.automationMode ?? (view?.automationOnly ? 'offline' : undefined)
  const mode = reportedMode && !view?.online ? 'offline' : reportedMode
  const autoJob = job && job.outlet >= 5 ? job : null
  function armDosing() {
    if (window.confirm('Confirm water is returning through the NFT channels, the probes are submerged, and the dosing lines feed the reservoir. Arm dosing now?')) {
      void request({ automation: 'arm-dosing', circulationConfirmed: true })
    }
  }
  const connectionStatus = <strong role="status" className={`tag ${view?.online ? 'green' : 'neutral'}`}>{connection}</strong>
  if (!view) return <FarmWorkspace view="wifi-outlets" title="Outlet controls"
    description="Manage automation on the farm controller." status={connectionStatus}>
    <section className="panel operator-empty"><Icon name="plug" size={26} /><div>
      <h2>{connection === 'Wi-Fi outlet testing is disabled' ? 'Outlet controls disabled' : 'Waiting for controller status'}</h2>
      <p>{connection === 'Wi-Fi outlet testing is disabled' ? 'This server has Wi-Fi outlet testing switched off.'
        : 'Live controls become available when the farm controller reports its state.'}</p>
      {error && <p role="alert">{error}</p>}</div></section>
  </FarmWorkspace>
  if (mode) {
    return <FarmWorkspace view="wifi-outlets" title="Outlet automation"
      description="Manage climate, lighting, and nutrient dosing on the farm controller." status={connectionStatus}>
      <div className="operator-workbench">
        <section className="panel operator-card" aria-labelledby="automation-title">
          <div className="operator-heading"><h2 id="automation-title">Climate and lighting</h2>
            <ControlSignal status={automationStatus(mode)} />
          </div>
          <div className="operator-loads">{loads.map(({ id, name, icon }) => {
            const status = outletStatus(view, id)
            return <article className={`operator-load${status.state === 'on' ? ' energized' : ''}`} key={id}>
              <span className="operator-icon"><Icon name={icon} /></span>
              <div><small>Outlet {id}</small><h3>{name}</h3></div>
              <ControlSignal status={status} />
            </article>
          })}</div>
          <p className="operator-caption">States reflect commands to the Uno. Pausing automation also disarms dosing.</p>
          <div className="operator-actions">
            <button className="button primary" type="button" onClick={() => void request({ automation: 'enable' })}
              disabled={sending || !view.online || mode !== 'paused' || !view.ready}>Enable automation</button>
            <button className="button stop" type="button" onClick={() => void request({ automation: 'pause' })}
              disabled={sending || !view.online || (mode === 'paused' && !active)}>Pause automation</button>
          </div>
        </section>
        <section className="panel operator-card operator-dosing" aria-labelledby="live-dosing-title">
          <div className="operator-heading"><h2 id="live-dosing-title"><Icon name="flask" /> Dosing</h2>
            <ControlSignal status={dosingStatus(view)} />
          </div>
          {view.online && view.dosingReview && <p className="operator-caution">Delivery is uncertain. Check the pump and dose journal before rearming.</p>}
          {!view.online && <p className="operator-caption">Waiting for the ESP32 to report dosing status.</p>}
          {view.online && !view.dosingReview && <p className="operator-caption">{view.dosingWaitingForEc
            ? 'New doses are on hold until a fresh EC reading passes the next dosing check.'
            : view.dosingArmed
              ? 'The ESP32 checks for a correction every five minutes.'
              : mode !== 'running' ? 'Enable automation before arming the dosing pumps.'
              : !view.dosingReady ? 'Waiting for the controller to report that dosing is ready to arm.'
              : 'Check circulation, submerged probes, and dosing lines before arming.'}</p>}
          <div className="operator-actions"><button className="button subtle" type="button" onClick={armDosing}
            disabled={sending || !view.online || mode !== 'running' || !view.ready || !view.dosingReady || view.dosingReview || view.dosingArmed || view.dosingWaitingForEc}>Arm dosing</button></div>
        </section>
      </div>
      {autoJob && <p className="operator-feedback" role="status"><strong>Last command</strong> {autoJob.outlet === 5 ? 'Enable automation' : autoJob.outlet === 7 ? 'Arm dosing' : 'Pause automation'} · {
        autoJob.status === 'finished' ? 'Confirmed by ESP32' : statuses[autoJob.status]
      }</p>}
      {error && <p role="alert" className="alert error">{error}</p>}
    </FarmWorkspace>
  }
  return <FarmWorkspace view="wifi-outlets" title="Wi-Fi outlet test" description="Local operator access · Dosing disabled" status={connectionStatus}>
    <section className="panel operator-card operator-test" aria-labelledby="wifi-outlet-title">
      <h2 id="wifi-outlet-title">Test outlets</h2>
      <p className="operator-caution">Each pulse switches a real appliance on for three seconds. Check the appliance is ready before starting.</p>
      <div className="operator-loads">{manualLoads.map(({ id, name, icon }) => <article className="operator-load" key={id}>
        <span className="operator-icon"><Icon name={icon} /></span>
        <div><small>Outlet {id}</small><h3>{name}</h3></div>
        <button className="button test" type="button" aria-label={`Pulse ${name} for 3 seconds`}
          disabled={sending || !view.online || !view.ready} onClick={() => void request({ outlet: id })}>Pulse outlet {id} for 3 s</button>
      </article>)}</div>
      {job && <p aria-live="polite">Outlet {job.outlet} · {statuses[job.status]} ·
        {job.acknowledged ? ' Uno acknowledged ON' : ' No Uno ON acknowledgment recorded'}</p>}
      <button className="button stop" type="button" onClick={() => void request({ outlet: 0 })} disabled={sending || !active}>Stop test</button>
      {error && <p role="alert">{error}</p>}
      <p className="panel-note">Acknowledgment reports commanded state. Check the appliance for its actual response.</p>
    </section>
  </FarmWorkspace>
}
