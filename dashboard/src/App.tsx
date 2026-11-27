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
import type { Command, Point, Reading, ScenarioID, Snapshot } from './api'

const clock = (at: string) => new Date(at).toLocaleTimeString([], { hour: '2-digit', minute: '2-digit', second: '2-digit' })
const shortClock = (at: string) => new Date(at).toLocaleTimeString([], { hour: '2-digit', minute: '2-digit' })
const message = (error: unknown) => error instanceof Error ? error.message : 'Request failed. Refresh state before another command.'

function Icon({ name, size = 20 }: { name: string; size?: number }) {
  const paths: Record<string, string> = {
    grid: 'M3 3h7v7H3z M14 3h7v7h-7z M3 14h7v7H3z M14 14h7v7h-7z',
    wave: 'M2 12c3-10 7 10 10 0s7 10 10 0 M2 18h20',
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

function SensorCard({ reading, lagMs }: { reading: Reading; lagMs: number }) {
  const age = reading.ageMs === null ? null : reading.ageMs + lagMs
  const quality = reading.quality === 'missing' ? 'missing' : (age ?? 0) > 10000 ? 'stale' : reading.quality
  const icon = reading.id === 'ph' ? 'flask' : reading.id === 'ec' ? 'wave' : reading.id === 'humidity' ? 'drop' : 'temperature'
  return <article className={`sensor-card ${quality}`} aria-label={`${reading.name} reading`}>
    <div className="sensor-heading"><span>{reading.name}</span><Icon name={icon} /></div>
    <div className="sensor-value">{reading.value === null ? '—' : reading.value.toLocaleString(undefined, { minimumFractionDigits: reading.id === 'ec' ? 0 : 1, maximumFractionDigits: reading.id === 'ph' ? 2 : reading.id === 'ec' ? 0 : 1 })}<span>{reading.unit}</span></div>
    <div className="sensor-foot"><span className={`quality ${quality}`}>{quality === 'valid' ? 'Fresh sample' : quality === 'missing' ? 'Sensor missing' : 'Stale reading'}</span><span>{age === null ? 'No sample' : `${Math.floor(age / 1000)}s ago`}</span></div>
  </article>
}

/** Segments break at missing values; the chart never joins across a failed read. */
function Trend({ history, readings }: { history: Point[]; readings: Reading[] }) {
  const [metric, setMetric] = useState<Reading['id']>('ph')
  const reading = readings.find(r => r.id === metric)!
  const valid = history.map(p => p[metric]).filter((v): v is number => v !== null)
  const low = valid.length ? Math.min(...valid) : 0
  const high = valid.length ? Math.max(...valid) : 1
  const padding = Math.max((high - low) * .3, metric === 'ec' ? 10 : .03)
  const bottom = low - padding, top = high + padding
  const y = (value: number) => 185 - ((value - bottom) / (top - bottom)) * 155
  const x = (i: number) => 55 + i / Math.max(1, history.length - 1) * 685
  const segments: string[] = []; let segment = ''
  history.forEach((p, i) => {
    const value = p[metric]
    if (value === null) { if (segment) segments.push(segment); segment = ''; return }
    segment += `${segment ? ' L' : 'M'}${x(i).toFixed(1)},${y(value).toFixed(1)}`
  })
  if (segment) segments.push(segment)
  return <section className="panel trend" id="sensors">
    <div className="panel-heading"><div><p className="eyebrow">RESERVOIR INSIGHTS</p><h2>Sensor trends</h2></div><label className="sr-only" htmlFor="trend-metric">Trend sensor</label><select id="trend-metric" value={metric} onChange={e => setMetric(e.target.value as Reading['id'])}>{readings.map(r => <option key={r.id} value={r.id}>{r.name}</option>)}</select></div>
    <div className="trend-summary"><span className="line-key" />{reading.name}<span className="muted">{reading.unit} · synthetic data</span><span className="trend-range">{valid.length ? `${low.toFixed(metric === 'ec' ? 0 : 2)} – ${high.toFixed(metric === 'ec' ? 0 : 2)}` : 'No valid samples'}</span></div>
    <svg className="chart" viewBox="0 0 760 225" role="img" aria-label={`${reading.name} simulated trend in ${reading.unit}`}>
      <title>Synthetic {reading.name} readings. No hardware measurements.</title>
      {[0, .5, 1].map(f => <g key={f}><line x1="55" x2="740" y1={30 + 155 * f} y2={30 + 155 * f} stroke="#e6ece8" strokeDasharray="4 5" /><text x="44" y={35 + 155 * f} textAnchor="end">{(top - (top - bottom) * f).toFixed(metric === 'ec' ? 0 : 2)}</text></g>)}
      {segments.map((d, i) => <path key={i} d={d} fill="none" stroke="#367e63" strokeWidth="3" strokeLinecap="round" strokeLinejoin="round" />)}
      {history.length > 0 && <><text x="55" y="217">{shortClock(history[0].at)}</text><text x="398" y="217" textAnchor="middle">{shortClock(history[Math.floor(history.length / 2)].at)}</text><text x="740" y="217" textAnchor="end">{shortClock(history[history.length - 1].at)}</text></>}
    </svg>
    <div className="mobile-chart-caption"><span>Range: {valid.length ? `${low.toFixed(metric === 'ec' ? 0 : 2)}–${high.toFixed(metric === 'ec' ? 0 : 2)} ${reading.unit}` : 'No valid values'}</span><span>{history.length ? `${shortClock(history[0].at)}–${shortClock(history[history.length - 1].at)}` : ''}</span></div>
    <p className="panel-note">Last 60 samples · starts with a synthetic two-minute baseline. EC units apply to this simulator only.</p>
  </section>
}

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
