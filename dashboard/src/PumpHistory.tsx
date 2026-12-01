import { useEffect, useState } from 'react'

type Run = {sequence:number, localTime?:string, confirmedMask:number, configuredMl:number}
const pumps = ['Nutrient A', 'Nutrient B', 'pH Down']

export default function PumpHistory() {
  const [runs, setRuns] = useState<Run[]>()
  const [failed, setFailed] = useState(false)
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
  return <section className="panel">
    <div className="panel-heading"><h2>Pump history</h2></div>
    {failed && <p role="status">Pump history could not refresh.</p>}
    {runs?.length ? <div style={{overflow:'auto',maxHeight:'26rem'}}><table>
      <thead><tr><th>Correction started (Mountain)</th><th>Pump</th><th>Set to dispense</th></tr></thead>
      <tbody>{runs.flatMap(run => pumps.map((name,index) =>
        (run.confirmedMask & (1 << index)) !== 0 && <tr key={run.sequence+'-'+index}>
          <td>{run.localTime ?? 'Time unavailable'}</td><td>{name}</td><td>{run.configuredMl} mL</td>
        </tr>))}</tbody></table></div>
      : <p>{runs ? 'No confirmed pump runs have synced yet.' : 'Loading pump history...'}</p>}
  </section>
}
