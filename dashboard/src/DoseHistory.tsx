import type { Command, Snapshot } from './api'

type Props = {
  state: Snapshot
  disabled: boolean
  run: (action: Command['action']) => void
}

export default function DoseHistory({state, disabled, run}: Props) {
  const {journal, preview} = state.dosing
  const {phase, mixSecondsRemaining, pumps, history} = journal
  const available = phase === 'idle' || (phase === 'mixing' && mixSecondsRemaining === 0)
  const nutrients = pumps.filter(p => p.address === 4 || p.address === 3)
  const canStartPair = available && preview.nutrients &&
    nutrients.length === 2 && nutrients.every(p => p.reservedMl < p.limitMl)
  return <section className="panel" aria-labelledby="dose-history-title">
    <div className="panel-heading"><div><h2 id="dose-history-title">Dose history and pump limits</h2>
      <p className="subtitle">Simulated volumes · Each reservation is 1 mL per pump</p></div></div>
    <p>Choose a dosing scenario in the Simulation lab. The pair starts together, with 1 mL reserved for each pump. Confirm each simulated delivery to start the five-minute mixing interval.</p>
    <div className="outlet-grid">{pumps.map(p => <article className="outlet-card" key={p.address} aria-label={p.name + ' allowance'}>
      <h3>{p.name}</h3>{p.address === 1 ? <p>pH dosing direction unassigned</p> :
        <><strong>{p.limitMl - p.reservedMl} mL remaining</strong><p>{p.reservedMl} mL reserved of {p.limitMl} mL example limit</p></>}</article>)}</div>
    <p><strong>{phase === 'review' ? 'Review required' : phase === 'dispensing' ? 'Simulated delivery in progress' : phase === 'idle' ? 'Ready for a recommendation' :
      mixSecondsRemaining ? 'Mixing · ' + mixSecondsRemaining + ' seconds remaining' : 'Mixing interval complete'}</strong></p>
    {phase === 'review' && <p>Delivery needs review. Both reservations count toward the limits. Acknowledging the review starts a fresh five-minute mixing wait.</p>}
    <div className="control-actions">
      <button className="button subtle" disabled={disabled || !canStartPair} onClick={() => run('dose_pair')}>Simulate A + B dose</button>
      <button className="button subtle" disabled={disabled || !canStartPair} onClick={() => run('dose_pair_fail')}>Simulate failed B start</button>
      <button className="button subtle" disabled={disabled || phase !== 'dispensing'} onClick={() => run('dose_confirm')}>Confirm next simulated pump</button>
      <button className="button subtle" disabled={disabled} onClick={() => run('dose_restart')}>Restart dosing controller</button>
      {phase === 'review' && <button className="button subtle" disabled={disabled} onClick={() => run('dose_review')}>Acknowledge uncertain delivery</button>}
    </div>
    {history.length ? <div className="event-table"><table><caption>Simulated dose history</caption><thead><tr><th>Time reserved</th><th>Reserved together</th><th>Delivery record</th></tr></thead>
      <tbody>{history.map((entry,index) => <tr key={index}><td>{new Date(entry.at).toLocaleTimeString()}</td><td>{entry.portions.map(p => pumps[p.pump].name + ' 1 mL').join(' + ')}</td>
        <td>{entry.portions.map(p => pumps[p.pump].name + ': ' + (p.startFailed ? (entry.reviewed ? 'start failed (reviewed)' : 'start failed') : p.confirmed ? 'confirmed' : entry.reviewed ? 'uncertain (reviewed)' : phase === 'review' ? 'uncertain' : 'started, confirmation pending')).join(' · ')}</td></tr>).reverse()}</tbody></table></div> : <p>No simulated doses reserved yet.</p>}
    <p className="panel-note">A dosing-controller restart keeps the journal. Reset simulation or restarting the Go server clears this session.</p>
  </section>
}
