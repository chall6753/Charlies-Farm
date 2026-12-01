import DoseHistory from './DoseHistory'
import PumpCalibration from './PumpCalibration'
import GrowCamera from './GrowCamera'
/** Simulation workspace. Polls atomic API snapshots and sends explicit commands.
 * UI state never substitutes for controller ACKs. No optimistic ON, automatic
 * POST retry, device connection, or dosing enable control exists in this app.
 */
import { useEffect, useState } from 'react'
import type { CSSProperties } from 'react'
import { getState, resetSimulation, selectScenario, sendCommand } from './api'
import type { Command, ScenarioID, Snapshot } from './api'
import { Icon, SensorCard, Trend } from './SensorPanels'

const clock = (at: string) => new Date(at).toLocaleTimeString([], { hour: '2-digit', minute: '2-digit', second: '2-digit' })
const message = (error: unknown) => error instanceof Error ? error.message : 'Request failed. Refresh state before another command.'

/** Last ACK is supplied by the simulated Uno and can be unknown after reset. */
function ClimateLink({ outlet, demand, canRun, test }: {
  outlet: Snapshot['outlets'][number]; demand: boolean; canRun: boolean; test: () => void
}) {
  return <>
    <dl className="state-list">
      <div><dt>Climate requested</dt><dd>{demand ? 'ON' : 'OFF'}</dd></div>
      <div><dt>Outlet {outlet.id} last ACK</dt><dd>{outlet.acknowledged === null ? 'Unknown' : outlet.acknowledged ? 'ON' : 'OFF'}</dd></div>
    </dl>
    <button className="button test" disabled={!canRun || !demand} onClick={test}>Test request · 30s</button>
  </>
}

export default function App() {
  const [snapshot, setSnapshot] = useState<Snapshot | null>(null)
  const [online, setOnline] = useState(false)
  const [connectionError, setConnectionError] = useState('')
  const [actionError, setActionError] = useState('')
  const [notice, setNotice] = useState('')
  const [busy, setBusy] = useState(false)
  const [stopping, setStopping] = useState(false)
  const [receivedAt, setReceivedAt] = useState(0)
  const [wallNow, setWallNow] = useState(Date.now())

  useEffect(() => {
    let cancelled = false
    let timer: ReturnType<typeof setTimeout>
    const controller = new AbortController()
    const poll = async () => {
      try {
        const state = await getState(controller.signal)
        if (cancelled) return
        // Concurrent refreshes or a slow response cannot roll the visible state
        // backwards. A process restart has a new instance ID and revision series.
        setSnapshot(old => !old || state.instanceId !== old.instanceId || state.revision >= old.revision ? state : old)
        setOnline(true); setConnectionError(''); setReceivedAt(Date.now())
      } catch (error) {
        if (cancelled) return
        setOnline(false); setConnectionError(message(error))
      } finally { if (!cancelled) timer = setTimeout(poll, 500) }
    }
    void poll()
    return () => { cancelled = true; controller.abort(); clearTimeout(timer) }
  }, [])
  useEffect(() => { const timer = setInterval(() => setWallNow(Date.now()), 500); return () => clearInterval(timer) }, [])

  const healthy = online && wallNow - receivedAt < 4000
  const lagMs = Math.max(0, wallNow - receivedAt)
  const canRun = healthy && !busy && snapshot?.link.state === 'ready' && !snapshot.link.awaitingAck
  const canConnect = healthy && !busy && !snapshot?.link.awaitingAck && snapshot?.link.state !== 'running'

  async function mutate(work: () => Promise<unknown>, accepted: string, priorityStop = false) {
    priorityStop ? setStopping(true) : setBusy(true)
    setActionError(''); setNotice('')
    try { await work(); setNotice(accepted) }
    catch (error) { setActionError(`${message(error)} No command is retried automatically.`) }
    finally { priorityStop ? setStopping(false) : setBusy(false) }
  }
  const command = (action: Command['action'], outletId?: number) => mutate(() => sendCommand(action, outletId),
    action === 'stop' ? 'STOP accepted by the simulator. Check the controller state below.' : 'Request accepted. Controller acknowledgment is shown separately.', action === 'stop')

  return <div className="app-shell">
    <aside className="sidebar">
      <a className="brand" href="#overview"><img src="/sprout.svg" alt="" width="45" height="45" /><span>Charlie’s Farm<small>HYDROPONICS WORKSPACE</small></span></a>
      <p className="nav-label">YOUR WORKSPACE</p>
      <nav aria-label="Workspace"><a className="selected" href="#overview"><Icon name="grid" /> Overview</a><a href="#sensors"><Icon name="wave" /> Sensor trends</a><a href="/?view=telemetry"><Icon name="wave" /> Device telemetry</a><a href="#outlets"><Icon name="plug" /> Outlet controls</a><a href="#grow-camera">Grow Camera</a><a href="#events"><Icon name="clock" /> Activity log</a></nav>
      <div className="sidebar-note"><Icon name="leaf" size={28} /><h3>Build before you grow.</h3><p>Explore the system and its failure behavior, without connecting equipment.</p><span className="sidebar-tag">SIMULATION WORKSPACE</span></div>
      <div className="sidebar-footer"><span className={`connection-dot ${healthy ? 'connected' : ''}`} /><span>{healthy ? 'Local API connected' : 'Waiting for local API'}<small>Controls are simulated</small></span></div>
    </aside>

    <main id="overview">
      <header className="topbar"><span>Workspace <span className="breadcrumb-separator">/</span> <strong>Overview</strong></span><span className="topbar-status"><Icon name="clock" size={16} />{snapshot ? clock(snapshot.serverNow) : 'Connecting…'}<span className={`tag ${healthy ? 'green' : 'neutral'}`}>{healthy ? 'API connected' : 'API unavailable'}</span></span></header>
      <div className="page-content">
        <section className="page-heading"><div><p className="eyebrow">CHARLIE’S FARM / CONTROL ROOM</p><h1>A clearer view of your farm.</h1><p>Sensors, outlets, and every decision in between.</p></div><button className="button subtle" disabled={!healthy || busy} onClick={() => void mutate(resetSimulation, 'Simulation reset. All modeled outputs are OFF and the link is disconnected.')}><Icon name="refresh" size={17} /> Reset simulation</button></section>
        <div className="simulation-banner"><div className="simulation-label"><Icon name="flask" /><strong>Simulation mode</strong><span className="banner-divider" />Synthetic readings. No hardware commands.</div><span className="dosing-lock"><Icon name="lock" size={17} />Dosing disabled</span></div>
        {!healthy && <div className="alert warning" role="alert"><strong>{snapshot ? 'API connection lost. Displaying the last received state.' : 'Waiting for the local simulator.'}</strong><span>{connectionError || 'Connecting to the Go API…'} Controls remain unavailable until a fresh simulation response arrives.</span></div>}
        {actionError && <div className="alert error" role="alert">{actionError}<button aria-label="Dismiss command error" onClick={() => setActionError('')}>×</button></div>}
        <div className="live-notice" role="status" aria-live="polite">{notice}</div>
        <GrowCamera />
        {!snapshot ? <section className="panel loading"><Icon name="leaf" size={36} /><h2>Preparing your simulation workspace</h2><p>The dashboard will appear when the local Go simulator responds.</p></section> : <>
          <section className="sensor-grid" aria-label="Current simulated sensor readings">{snapshot.readings.map(r => <SensorCard key={r.id} reading={r} lagMs={lagMs} />)}</section>
          <div className="insights-grid"><Trend history={snapshot.history} readings={snapshot.readings} />
            <section className="panel lab" aria-labelledby="lab-title"><div className="panel-heading"><div><p className="eyebrow">LEARN BY EXPLORING</p><h2 id="lab-title">Simulation lab</h2></div><span className="icon-tile"><Icon name="flask" /></span></div>
              <p>See how the system responds when conditions change.</p>
              <label htmlFor="scenario">Active scenario</label><select id="scenario" value={snapshot.scenario} disabled={!healthy || busy} onChange={e => void mutate(() => selectScenario(e.target.value as ScenarioID), 'Scenario applied to the simulation.')}>
                {snapshot.scenarios.map(s => <option key={s.id} value={s.id}>{s.name}</option>)}
              </select>
              <p className="scenario-description">{snapshot.scenarios.find(s => s.id === snapshot.scenario)?.description}</p>
              <button className="text-button" disabled={!healthy || busy || snapshot.scenario === 'normal'} onClick={() => void mutate(() => selectScenario('normal'), 'Healthy readings restored. No outlet run is replayed.')}><Icon name="refresh" size={16} /> Restore healthy readings</button>
              <div className="lab-footer"><Icon name="lock" size={18} /><p><strong>Observe, don’t dose.</strong>Dosing and physical outlet control are disabled.</p></div>
            </section>
          </div>

          <section className="panel" aria-labelledby="climate-title">
            <div className="panel-heading"><div><h2 id="climate-title">Fan and heater decisions</h2>
              <p className="subtitle">Simulation only · heater on outlet {snapshot.climate.heaterOutlet}, fan on outlet {snapshot.climate.fanOutlet}. Physical appliance assignments are unverified.</p></div></div>
            <div className="outlet-grid">
              <article className="outlet-card" aria-label="Heater decision">
                <h3>Water heater</h3><strong>{snapshot.climate.heater ? 'Heat requested' : 'Heat off'}</strong>
                <ClimateLink outlet={snapshot.outlets.find(o => o.id === snapshot.climate.heaterOutlet)!} demand={snapshot.climate.heater} canRun={!!canRun} test={() => void command('climate_test', snapshot.climate.heaterOutlet)} />
                <p>Water temperature: {snapshot.readings.find(r => r.id === 'water')?.quality}</p>
                <p>Requests heat at or below 18 °C, clears at 20 °C.</p>
              </article>
              <article className="outlet-card" aria-label="Fan decision">
                <h3>Fan</h3><strong>{snapshot.climate.fan ? 'Fan requested' : 'Fan off'}</strong>
                <ClimateLink outlet={snapshot.outlets.find(o => o.id === snapshot.climate.fanOutlet)!} demand={snapshot.climate.fan} canRun={!!canRun} test={() => void command('climate_test', snapshot.climate.fanOutlet)} />
                <p>Temperature demand: {snapshot.climate.fanForTemperature ? 'on' : 'off'} · Humidity demand: {snapshot.climate.fanForHumidity ? 'on' : 'off'}</p>
                <p>Humidity: {snapshot.readings.find(r => r.id === 'humidity')?.quality}</p>
                <p>Requests fan at 26 °C or 75% RH, clears each demand at 24 °C or 65% RH respectively.</p>
              </article>
            </div>
            <p className="panel-note">Connect under Outlet controls, then test one or both climate requests. If one demand clears, the other keeps running to its original deadline. A restart requires a fresh connection and test. Physical state is unknown.</p>
            <div className="control-actions">
              <button className="button test" disabled={!canRun || !snapshot.climate.heater || !snapshot.climate.fan} onClick={() => void command('climate_test')}>Test heater and fan · 30s</button>
              <button className="button subtle" disabled={!healthy || busy} onClick={() => void command('restart_uno')}>Restart simulated Uno</button>
            </div>
          </section>

          <section className="panel" aria-labelledby="dosing-preview-title">
            <div className="panel-heading"><div><h2 id="dosing-preview-title">Dosing preview</h2>
              <p className="subtitle">Simulated recommendations · Pumps disabled</p></div></div>
            <div className="outlet-grid">
              <article className="outlet-card" aria-label="pH recommendation">
                <h3>pH</h3><strong>{snapshot.dosing.preview.ph === 'lower-pH' ? 'pH Down recommended' :
                  snapshot.dosing.preview.phReason === 'low-pH-attention' ? 'Low pH needs attention' : 'No pH adjustment'}</strong>
                <p>{snapshot.dosing.preview.phReason === 'invalid-sensor' ? 'Requires a fresh, valid pH reading.' :
                  snapshot.dosing.preview.phReason === 'low-pH-attention' ? 'Check the reservoir. No pH dose recommended.' :
                  snapshot.dosing.preview.phPumpAddress !== undefined ? `Pump 3 · I²C 0x${snapshot.dosing.preview.phPumpAddress.toString(16).padStart(2, '0')}` :
                  'pH Down at 6.3 or above. Operator attention at 5.5 or below.'}</p>
              </article>
              <article className="outlet-card" aria-label="Nutrient recommendation">
                <h3>Nutrients</h3><strong>{snapshot.dosing.preview.nutrients ? 'Add nutrients A + B' : 'No nutrients recommended'}</strong>
                <p>{snapshot.dosing.preview.nutrientReason === 'invalid-sensor' ? 'Requires fresh, valid EC and water temperature.' : snapshot.dosing.preview.nutrientReason === 'EC-units-unconfirmed' ? 'EC units are unconfirmed.' : 'Preview threshold: below 1200 µS/cm with fresh water temperature.'}</p>
              </article>
            </div>
            <p className="panel-note">These example thresholds use synthetic readings. Try a dosing scenario in the Simulation lab.</p>
          </section>

          <DoseHistory state={snapshot} disabled={!healthy || busy} run={action => void mutate(() => sendCommand(action), "Simulated dose journal updated.")} />
          <PumpCalibration pumps={snapshot.dosing.journal.pumps} />

          <section className="panel outlet-panel" id="outlets"><div className="panel-heading"><div><p className="eyebrow">ESP32 → UNO · SIMULATED</p><h2>Outlet controls</h2><p className="subtitle">Confirmed wiring map. Appliance assignments are still unset.</p></div><div className="control-actions"><span className={`tag ${snapshot.link.state === 'fault' ? 'amber' : snapshot.link.state === 'ready' || snapshot.link.state === 'running' ? 'green' : 'neutral'}`}>{snapshot.link.awaitingAck ? 'Awaiting ACK' : snapshot.link.state}</span><button className="button primary" disabled={!canConnect} onClick={() => void command('connect')}><Icon name="plug" size={17} />Connect simulation</button><button className="button stop" disabled={!healthy || stopping} onClick={() => void command('stop')}><Icon name="stop" size={16} />Stop all</button></div></div>
            <div className="outlet-grid">{snapshot.outlets.map(o => <article className={`outlet-card ${o.controllerCommanded ? 'active' : ''}`} key={o.id} aria-label={`Outlet ${o.id}`}>
              <div className="outlet-title"><span className="outlet-number"><Icon name="plug" /></span><h3>Outlet {o.id}</h3><span className={`tag ${o.controllerCommanded ? 'green' : 'neutral'}`}>{o.controllerCommanded ? 'ON · model' : 'OFF · model'}</span></div>
              <p className="outlet-map">D{o.pin} <span>·</span> {o.board}</p><span className="contact-label">{o.contact}{o.contact === 'COM–NC' ? ' · inverted at outlet' : ''}</span>
              <dl className="state-list"><div><dt>Requested</dt><dd>{o.requested ? 'ON' : 'OFF'}</dd></div><div><dt>Last acknowledgment</dt><dd>{o.acknowledged === null ? 'Unknown' : o.acknowledged ? 'ON' : 'OFF'}</dd></div><div><dt>Physical feedback</dt><dd className="muted">Unverified</dd></div></dl>
              <div className="run-time"><span>{o.controllerCommanded ? `${Math.ceil(o.remainingMs / 1000)}s remaining` : 'No active run'}</span><span>{o.onLevel} = ON</span></div><div className="run-track"><span style={{ '--remaining': `${Math.min(100, o.remainingMs / 30000 * 100)}%` } as CSSProperties} /></div>
              <div className="outlet-buttons"><button className="button test" disabled={!canRun} onClick={() => void command('test', o.id)}>Test · 3s</button><button className="button subtle" disabled={!canRun} onClick={() => void command('on', o.id)}>On · 30s</button></div>
            </article>)}</div>
            <p className="outlet-note"><Icon name="lock" size={16} />Manual tests run one outlet at a time. Reconnect after each run or fault. An ACK confirms commanded state, not physical power. Outlet 2’s NC contact has separate reset/power-loss limits.</p>
          </section>

          <section className="panel events" id="events"><div className="panel-heading"><div><p className="eyebrow">A TRACE OF EVERY CHANGE</p><h2>Activity log</h2></div><span className="tag neutral">Session only · latest 100 events</span></div>
            <div className="event-table" role="region" aria-label="Simulation event history" tabIndex={0}><table><thead><tr><th>Time</th><th>Event</th><th>What happened</th></tr></thead><tbody>{snapshot.events.map(event => <tr key={event.id}><td>{clock(event.at)}</td><td><span className={`event-kind ${event.level}`}>{event.kind}</span></td><td>{event.message}</td></tr>)}</tbody></table></div>
          </section>
          <footer className="page-footer"><span><Icon name="leaf" size={16} /> Charlie’s Farm · A foundation for growing</span><a href="/api/v1/openapi.json" target="_blank" rel="noreferrer">API contract v1</a><span>Sensors and controls are simulated</span></footer>
        </>}
      </div>
    </main>
  </div>
}
