import { useEffect, useState } from 'react'
import type { FormEvent } from 'react'

const endpoint = '/api/v1/wifi-outlets?settings=rules'
const groups = [
  ['Nutrients and pH', [
    ['ecLow','Nutrients below (µS/cm)',1,10000,1], ['phLow','Hold at or below pH',0,14,100], ['phHigh','pH Down at or above',0,14,100],
  ]],
  ['Heater · Outlet 1', [
    ['heatOn','On at or below (°C)',0,50,10], ['heatOff','Off at or above (°C)',0,50,10],
  ]],
  ['Light · Outlet 3 · Mountain time', [
    ['lightOn','Lights on',0,1439,0], ['lightOff','Lights off',0,1439,0],
  ]],
  ['Fan · Outlet 4', [
    ['fanOn','On at temperature (°C)',0,50,10], ['fanOff','Clear at temperature (°C)',0,50,10],
    ['humidityOn','On at humidity (%)',0,100,10], ['humidityOff','Clear at humidity (%)',0,100,10],
  ]],
] as const
type Settings = {values: Record<string,number>, version:string, applied:boolean, online:boolean, controllerSeen:boolean, saved:boolean}
function format(s: Settings) {
  const fields: Record<string,string> = {}
  for(const [,group] of groups) for(const [key,,,,scale] of group) {
    const n=s.values[key]
    fields[key]=scale ? String(n/scale) : [Math.floor(n/60),n%60].map(x=>String(x).padStart(2,'0')).join(':')
  }
  return fields
}
export default function RuleEditor() {
  const [current,setCurrent]=useState<Settings>()
  const [draft,setDraft]=useState<Record<string,string>>({})
  const [base,setBase]=useState('')
  const [error,setError]=useState('')
  const [saving,setSaving]=useState(false)
  useEffect(()=>{
    const controller=new AbortController()
    let timer: ReturnType<typeof setTimeout>
    let initialized=false
    async function poll() {
      try {
        const res=await fetch(endpoint,{cache:'no-store',signal:controller.signal})
        if(!res.ok) throw Error()
        const data:Settings=await res.json()
        if(controller.signal.aborted) return
        setCurrent(data)
        if(!initialized) {setDraft(format(data)); setBase(data.version); initialized=true}
      } catch {if(!controller.signal.aborted) setCurrent(undefined)}
      finally {if(!controller.signal.aborted) timer=setTimeout(poll,3000)}
    }
    void poll()
    return ()=>{controller.abort();clearTimeout(timer)}
  },[])
  async function save(event:FormEvent) {
    event.preventDefault()
    const values:Record<string,number>={}
    for(const [,group] of groups) for(const [key,,,,scale] of group) {
      if(scale) values[key]=Math.round(Number(draft[key])*scale)
      else {const [h,m]=draft[key].split(':').map(Number);values[key]=h*60+m}
    }
    setSaving(true);setError('')
    try {
      const res=await fetch(endpoint,{method:'POST',headers:{'Content-Type':'application/json','X-Farm-Local':'outlet-test'},body:JSON.stringify({previous:base,values})})
      const data=await res.json()
      if(!res.ok) throw Error(data.error?.message || 'Save failed.')
      setCurrent(data);setBase(data.version);setDraft(format(data))
    } catch(e) {setError(e instanceof Error ? e.message : 'Save failed.')}
    finally {setSaving(false)}
  }
  const status=!current ? 'Settings unavailable' : current.online && current.applied ? 'Confirmed by ESP32' :
    !current.controllerSeen ? (current.saved ? 'Saved · waiting for compatible ESP32' : 'Wi-Fi settings require the ESP32 USB update') :
    current.online ? 'Waiting for ESP32 confirmation' : 'Controller confirmation offline'
  return <form className="farm-rules" onSubmit={save}>
    {groups.map(([title,group])=><section className="panel" key={title}><div className="panel-heading"><h2>{title}</h2></div>
      <div className="rule-fields">{group.map(([key,label,min,max,scale])=><label key={key}>{label}
        <input required disabled={!current || saving} type={scale ? 'number' : 'time'} min={scale ? min : undefined}
          max={scale ? max : undefined} step={scale ? 1/scale : 60} value={draft[key] ?? ''}
          onChange={e=>setDraft({...draft,[key]:e.target.value})}/></label>)}</div>
    </section>)}
    <div><button className="button primary" disabled={!current || saving}>{saving ? 'Saving…' : 'Save rules'}</button>
    <p role="status">{status}</p>{error && <p role="alert">{error}</p>}</div>
  </form>
}
