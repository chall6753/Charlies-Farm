import { useEffect, useState } from 'react'
import './farm-records.css'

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
  const [visible, setVisible] = useState(5)
  return <section className="panel farm-record" aria-labelledby="dosing-activity">
    <div className="panel-heading"><h2 id="dosing-activity">Dosing activity</h2></div>
    <p className="record-intro">Changes observed by the farm PC, with EC and pH from the latest sample within 20 seconds.</p>
    {failed && <p className="record-message warning" role="status">Activity could not refresh.{events?.length ? ' Showing the last synced events.' : ''}</p>}
    {events?.length ? <>
      <ol className="farm-record-timeline" aria-label="Dosing state changes, newest first">
        {events.slice(0, visible).map(event => <li key={event.at} data-armed={event.armed}>
          <div className="record-event-header">
            <strong>Dosing {event.armed ? 'armed' : 'disarmed'}</strong>
            <time dateTime={event.at}>{activityTime(event.at)}</time>
          </div>
          {event.initial && <p className="record-note">First observation</p>}
          {(event.reason || (!event.armed && !event.initial)) && <p className="record-reason">{event.reason || 'Reason unavailable'}</p>}
          {event.review && <p className="record-review">Review required</p>}
          <dl className="record-readings">
            <div><dt>EC</dt><dd>{event.ec === null ? 'Unavailable' : `${event.ec} µS/cm`}</dd></div>
            <div><dt>pH</dt><dd>{event.ph ?? 'Unavailable'}</dd></div>
          </dl>
        </li>)}
      </ol>
      {events.length > visible && <button className="button subtle record-more" onClick={() => setVisible(count => count + 10)}>Show older events</button>}
    </> : !failed && <p className="record-message">{events ? 'Waiting for a controller report.' : 'Loading activity…'}</p>}
  </section>
}
