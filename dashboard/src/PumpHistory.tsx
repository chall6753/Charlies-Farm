import { useEffect, useState } from 'react'
import './farm-records.css'

type Run = {sequence:number, localTime?:string, confirmedMask:number, configuredMl:number}
const pumps = ['Nutrient A', 'Nutrient B', 'pH Down']

export default function PumpHistory() {
  const [runs, setRuns] = useState<Run[]>()
  const [failed, setFailed] = useState(false)
  const [visible, setVisible] = useState(6)
  useEffect(() => {
    const controller = new AbortController()
    let timer: ReturnType<typeof setTimeout>
    async function refresh() {
      try {
        const response = await fetch('/api/v1/wifi-outlets?activity=pump-history', {
          cache:'no-store', signal:AbortSignal.any([controller.signal, AbortSignal.timeout(5000)])
        })
        if (!response.ok) throw Error()
        const records: Run[] = await response.json()
        if (!controller.signal.aborted) {setRuns(records.reverse()); setFailed(false)}
      } catch {if (!controller.signal.aborted) setFailed(true)}
      finally {if (!controller.signal.aborted) timer=setTimeout(refresh,15000)}
    }
    void refresh()
    return () => {controller.abort(); clearTimeout(timer)}
  }, [])
  const rows = runs?.flatMap(run => pumps.flatMap((name, index) =>
    (run.confirmedMask & (1 << index)) !== 0 ? [{run, name}] : []))
  return <section className="panel farm-record" aria-labelledby="pump-history">
    <div className="panel-heading"><h2 id="pump-history">Pump history</h2></div>
    <p className="record-intro">Confirmed pump runs with their configured dose. Times mark the start of each correction in Mountain time.</p>
    {failed && <p className="record-message warning" role="status">Pump history could not refresh.{rows?.length ? ' Showing the last synced runs.' : ''}</p>}
    {rows?.length ? <>
      <table className="farm-pump-table" aria-label="Confirmed pump runs, newest first">
        <thead><tr><th scope="col">Pump</th><th scope="col">Started</th><th scope="col">Set dose</th></tr></thead>
        <tbody>{rows.slice(0, visible).map(({run, name}) =>
          <tr key={run.sequence + name}><th scope="row">{name}</th>
            <td>{run.localTime ? <time dateTime={run.localTime.replace(' ', 'T')}>{run.localTime}</time> : 'Time unavailable'}</td>
            <td>{run.configuredMl} mL</td>
          </tr>)}</tbody>
      </table>
      {rows.length > visible && <button className="button subtle record-more" onClick={() => setVisible(count => count + 12)}>Show older runs</button>}
    </> : !failed && <p className="record-message">{runs ? 'No confirmed pump runs have synced yet.' : 'Loading pump history…'}</p>}
  </section>
}
