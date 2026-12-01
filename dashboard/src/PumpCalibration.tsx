import { useEffect, useState } from 'react'
import type { FormEvent } from 'react'
import type { Snapshot } from './api'

type Trial = { seconds: number; ml: number }
type Notebook = Trial[][]
const key = 'charlies-farm.water-calibration.v1'
// Preserve existing trial slots, including the archived fourth slot.
// The simulator lists the installed pumps in physical bench order.
const emptyBook = (): Notebook => [[], [], [], []]
const example: Trial[] = [{ seconds: 10, ml: 5 }, { seconds: 20, ml: 10.4 }, { seconds: 30, ml: 14.7 }]
const rate = (t: Trial) => 60 * t.ml / t.seconds
const display = (v: number) => Number(v.toFixed(2)).toLocaleString(undefined, { maximumFractionDigits: 2 })

function valid(t: Trial) {
  return t && Number.isFinite(t.seconds) && t.seconds > 0 && Number.isFinite(t.ml) && t.ml >= 0 && Number.isFinite(rate(t))
}

// Pool volumes and times so a short trial does not get the weight of a long run.
function summary(trials: Trial[]) {
  if (!trials.length) return 'Needs measurement'
  const total = trials.reduce((sum, t) => ({ seconds: sum.seconds + t.seconds, ml: sum.ml + t.ml }), { seconds: 0, ml: 0 })
  const rates = trials.map(rate)
  const range = rates.reduce(([lo, hi], v) => [Math.min(lo, v), Math.max(hi, v)], [rates[0], rates[0]])
  const result = display(rate(total)) + ' mL/min'
  if (trials.some(t => t.ml === 0)) return result + ' · Check delivery (zero-volume trial)'
  if (trials.length === 1) return result + ' · Repeat to check consistency'
  return result + ' · Trial range ' + display(range[0]) + '–' + display(range[1]) + ' mL/min'
}

export default function PumpCalibration({pumps}: {pumps: Snapshot['dosing']['journal']['pumps']}) {
  const [initial] = useState(() => {
    try {
      const raw = localStorage.getItem(key)
      if (raw === null) return { book: emptyBook(), error: '' }
      const book = JSON.parse(raw)
      if (Array.isArray(book) && book.length === 4 && book.every(row => Array.isArray(row) && row.every(valid))) {
        return { book: book as Notebook, error: '' }
      }
    } catch { /* Storage can be blocked or contain an unreadable record. */ }
    return { book: emptyBook(), error: 'Saved trials could not be read. New entries will stay in this tab.' }
  })
  const [book, setBook] = useState(initial.book)
  const [pump, setPump] = useState(0)
  const [examples, setExamples] = useState(false)
  const [seconds, setSeconds] = useState('')
  const [ml, setMl] = useState('')
  const [error, setError] = useState('')
  const [storageError, setStorageError] = useState(initial.error)

  useEffect(() => {
    if (initial.error || book === initial.book) return
    try { localStorage.setItem(key, JSON.stringify(book)); setStorageError('') }
    catch { setStorageError('Browser storage unavailable. These entries are only in this tab.') }
  }, [book, initial])

  function record(event: FormEvent) {
    event.preventDefault()
    const trial = { seconds: Number(seconds), ml: Number(ml) }
    if (!seconds.trim() || !ml.trim() || !valid(trial)) {
      setError('Enter a positive run time and a collected volume of zero or more.')
      return
    }
    setBook(old => old.map((row, i) => i === pump ? [...row, trial] : row))
    setSeconds(''); setMl(''); setError('')
  }
  const trials = examples ? example : book[pump]
  return <section className="panel" aria-labelledby="pump-calibration">
    <div className="panel-heading"><div><h2 id="pump-calibration">Pump calibration</h2>
      <p className="subtitle">Plain-water measurements · Pumps disabled</p></div></div>
    <p>Fixed-volume calibrations accepted on November 26, 2026. The flow-rate notebook below saves new trials in this browser.</p>
    <div className="outlet-grid">{pumps.map((installed, i) => <article key={installed.address} className="outlet-card" aria-label={'Calibration pump ' + (i + 1)}>
      <h3>{installed.name}</h3><p>I²C address 0x{installed.address.toString(16).padStart(2, '0')}</p>
      <dl className="state-list">
        <div><dt>Saved calibration input</dt><dd>{installed.calibration.inputMl.toFixed(1)} mL</dd></div>
        <div><dt>Collected on 10 mL request</dt><dd>{installed.calibration.tenMlResults.map(v => v.toFixed(1) + ' mL').join(', ')}</dd></div>
        <div><dt>Collected on 1 mL request</dt><dd>{installed.calibration.oneMlResult === undefined ? 'Untested' : installed.calibration.oneMlResult.toFixed(1) + ' mL'}</dd></div>
      </dl>
      <p>{summary(book[i])}</p><small>{book[i].length} entered trials</small></article>)}</div>
    <div className="calibration-fields"><label>Calibration pump <select value={pump} onChange={e => { setPump(Number(e.target.value)); setSeconds(''); setMl(''); setError('') }}>
      {pumps.map((installed, i) => <option key={installed.address} value={i}>{installed.name}</option>)}</select></label>
      <label><input type="checkbox" checked={examples} onChange={e => setExamples(e.target.checked)} /> Show simulated example trials</label></div>
    {examples ? <p><strong>Example only</strong> · {summary(example)}</p> : <form onSubmit={record} className="calibration-fields">
      <label>Run time (s)<input type="number" step="any" min="0" required value={seconds} onChange={e => setSeconds(e.target.value)} /></label>
      <label>Collected water (mL)<input type="number" step="any" min="0" required value={ml} onChange={e => setMl(e.target.value)} /></label>
      <button className="button primary">Record trial</button></form>}
    {error && <p role="alert">{error}</p>}{storageError && <p role="alert">{storageError}</p>}
    {trials.length > 0 && <div className="event-table"><table><caption>{examples ? 'Simulated example' : pumps[pump].name} trial history</caption>
      <thead><tr><th>Trial</th><th>Seconds</th><th>mL</th><th>mL/min</th>{!examples && <th>Correction</th>}</tr></thead>
      <tbody>{trials.map((t, i) => <tr key={i}><td>{i + 1}</td><td>{display(t.seconds)}</td><td>{display(t.ml)}</td><td>{display(rate(t))}</td>
        {!examples && <td><button className="text-button" aria-label={'Remove trial ' + (i+1)} onClick={() => setBook(old => old.map((row, j) => j === pump ? row.filter((_, n) => n !== i) : row))}>Remove</button></td>}</tr>)}</tbody></table></div>}
    <p className="panel-note">Flow uses total collected volume and total run time. The range shows the lowest and highest individual trial rates.</p>
  </section>
}
