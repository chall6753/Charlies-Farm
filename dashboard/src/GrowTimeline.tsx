/** Load a planting's private photo dates and measured day averages once.
 * Missing dates have no values. Each JPEG is requested only when selected. */
import {useEffect, useState} from 'react'
import type {components} from './api-schema'
const metrics = [
  ['ph','pH','',2],['ec','EC','µS/cm',0],['water','Water','°C',1],['air','Air','°C',1],['humidity','Humidity','%',1],
] as const
type Timeline = components['schemas']['GrowTimeline']
const dateLabel = (s:string)=>new Date(s).toLocaleDateString('en-US',{month:'short',day:'numeric',year:'numeric',timeZone:'UTC'})

export default function GrowTimeline({id,name}:{id:number,name:string}){
  const [data,setData]=useState<Timeline>()
  const [failed,setFailed]=useState(false)
  const [photo,setPhoto]=useState(0)
  const [key,setKey]=useState<string>('ph')
  const [attempt,setAttempt]=useState(0)
  const url='/api/v1/grows?id='+id
  useEffect(()=>{
    const request=new AbortController()
    setFailed(false)
    fetch(url,{cache:'no-store',signal:AbortSignal.any([request.signal,AbortSignal.timeout(20000)])})
      .then(async response=>{
        if(!response.ok)throw Error()
        const next:Timeline=await response.json()
        if(!request.signal.aborted){setData(next);setPhoto(Math.max(0,next.dates.length-1))}
      }).catch(()=>{if(!request.signal.aborted)setFailed(true)})
    return ()=>request.abort()
  },[url,attempt])
  const dates=Object.keys(data?.days??{}).sort()
  const stamp=data?.dates[photo]
  const [,label,unit,precision]=metrics.find(m=>m[0]===key)!
  const series=dates.flatMap(d=>data?.days[d][key]?[{d,...data.days[d][key]}]:[])
  const lo=Math.min(...series.map(s=>s.avg)),hi=Math.max(...series.map(s=>s.avg))
  const value=(v:number)=>v.toFixed(precision)+' '+unit
  return <section id="gt-timeline" className="gt-card" aria-label="Growth timeline">
    <h2>{name} · Photos & conditions</h2>
    <p>Shared tent readings and daily photos from planting through the last day in this slot, in Mountain time.</p>
    {failed?<p role="alert">Archive unavailable. <button onClick={()=>setAttempt(a=>a+1)}>Try again</button></p>:!data?<p>Loading history…</p>:
    <div className="gt-archive">
      <div>
        {stamp?<><a href={url+'&photo='+stamp} target="_blank" rel="noreferrer"><img key={stamp} loading="lazy" alt={'Grow tent on '+stamp} src={url+'&photo='+stamp}/></a>
          <div className="gt-head"><button disabled={photo===0} aria-label="Previous photo" onClick={()=>setPhoto(photo-1)}>←</button>
          <b>{dateLabel(stamp)}</b><button aria-label="Next photo" disabled={photo===data.dates.length-1} onClick={()=>setPhoto(photo+1)}>→</button></div>
          {data.dates.length>1&&<input type="range" aria-label="Photo date" min={0} max={data.dates.length-1} value={photo} onChange={e=>setPhoto(Number(e.target.value))}/>}</>:<p>No daily photos available for these dates.</p>}
      </div>
      <div>
        <div className="gt-actions">{metrics.map(([k,title])=><button key={k} aria-pressed={key===k} onClick={()=>setKey(k)}>{title}</button>)}</div>
        {!series.length?<p>No {label} readings available for these dates.</p>:<>
          <h3>{label} · Daily averages</h3>
          <p>{series.length} {series.length===1?'day':'days'} recorded · {value(lo)}{hi!==lo?' to '+value(hi):''}</p>
          <div className="gt-table"><table>
            <thead><tr><th>Day</th><th>Low</th><th>Avg</th><th>High</th></tr></thead>
            <tbody>{[...series].reverse().map(s=><tr key={s.d} className={s.d===stamp?'gt-today':''}>
              <td>{dateLabel(s.d)}</td><td>{s.min.toFixed(precision)}</td>
              <td><strong>{s.avg.toFixed(precision)}</strong></td><td>{s.max.toFixed(precision)}</td></tr>)}</tbody>
          </table></div>
        </>}
      </div>
    </div>}
  </section>
}
