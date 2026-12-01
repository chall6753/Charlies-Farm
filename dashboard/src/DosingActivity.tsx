import { useEffect, useState } from 'react'

export type DoseEvent = {at:string, armed:boolean, initial:boolean, reason?:string, review:boolean, ec:number|null, ph:number|null, readingsAt:string|null}
export const activityTime = (at:string) => new Date(at).toLocaleString([], {month:'short',day:'numeric',hour:'numeric',minute:'2-digit',second:'2-digit',timeZone:'America/Denver',timeZoneName:'short'})

export function useDosingActivity() {
  const [events,setEvents]=useState<DoseEvent[]>()
  const [failed,setFailed]=useState(false)
  useEffect(()=>{
    const controller=new AbortController()
    let timer:ReturnType<typeof setTimeout>
    async function refresh() {
      try {
        const res=await fetch('/api/v1/wifi-outlets?activity=dosing',{cache:'no-store',signal:AbortSignal.any([controller.signal,AbortSignal.timeout(4000)])})
        if (!res.ok) throw Error()
        const rows:DoseEvent[]=await res.json()
        if(!controller.signal.aborted){setEvents(rows.reverse());setFailed(false)}
      } catch {if(!controller.signal.aborted)setFailed(true)}
      finally {if(!controller.signal.aborted)timer=setTimeout(refresh,5000)}
    }
    void refresh()
    return ()=>{controller.abort();clearTimeout(timer)}
  },[])
  return { events, failed }
}

export default function DosingActivity({ events, failed }: ReturnType<typeof useDosingActivity>) {
  return <section className="panel" aria-labelledby="dosing-activity">
    <div className="panel-heading"><h2 id="dosing-activity">Dosing activity</h2></div>
    <p className="subtitle">Time observed by the farm PC. EC and pH use the latest ESP32 sample received within 20 seconds.</p>
    {failed && <p role="status">Activity could not refresh.</p>}
    {events?.length ? <div style={{overflow:'auto',maxHeight:'26rem'}}><table><thead><tr><th>Observed</th><th>Dosing state</th><th>EC (µS/cm)</th><th>pH</th><th>Controller detail</th></tr></thead>
    <tbody>{events.map(e=><tr key={e.at}><td><time dateTime={e.at}>{activityTime(e.at)}</time></td>
    <td>{e.armed?'Armed':'Disarmed'}{e.initial?' · first observation':''}</td>
    <td>{e.ec??'Unavailable'}</td><td>{e.ph??'Unavailable'}</td>
    <td>{[e.reason || (!e.armed && !e.initial ? 'Reason unavailable' : ''), e.review ? 'Review required' : ''].filter(Boolean).join(' · ') || '—'}</td></tr>)}</tbody></table></div>
    : !failed && <p>{events?'Waiting for a controller report.':'Loading activity…'}</p>}
  </section>
}
