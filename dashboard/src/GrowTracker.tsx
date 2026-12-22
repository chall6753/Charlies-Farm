/** Private tent map. One edit creates independent plantings for selected holes.
 * Calendar dates come from the farm so age is independent of the viewer's zone. */
import {useEffect, useRef, useState, type FormEvent} from 'react'
import FarmWorkspace from './FarmWorkspace'
import GrowTimeline from './GrowTimeline'
import type {components} from './api-schema'
import './grow-tracker.css'

const endpoint = '/api/v1/grows'
const rows = ['Back', 'Middle', 'Front']
type Slot = components['schemas']['GrowSlot']
type Plant = components['schemas']['GrowPlant']
type Journal = components['schemas']['GrowJournal']
const pos = (s:Slot) => s.row + '·' + s.hole
const day = 86400000
const date = (d:string) => new Date(d).toLocaleDateString('en-US',{timeZone:'UTC',month:'short',day:'numeric',year:'numeric'})
const age = (p:Plant,today:string) => (Date.parse(p.ended || today)-Date.parse(p.planted))/day
const due = (p:Plant) => new Date(Date.parse(p.planted)+p.days*day).toISOString().slice(0,10)
const place = (s:Slot) => 'Row '+s.row+' · Slot '+s.hole

function Lettuce({name}:{name:string}) {
  const tone = /\b(red|ruby|rouge|purple)\b/i.test(name)?2:[0,1,3][[...name.toLowerCase()].reduce((v,c)=>v*31+c.charCodeAt(0)>>>0,0)%3]
  return <svg className={'gt-lettuce tone'+tone} viewBox="0 0 56 56" aria-hidden="true">
    {[0,1,2].map(layer=><g key={layer} transform={'translate(28 28) rotate('+layer*34+') scale('+[1,.7,.4][layer]+')'}>
      {[0,72,144,216,288].map(angle=><g key={angle} transform={'rotate('+angle+')'}>
        <path d="M0 3 C-9 -2 -16 -13 -10 -19 Q-11 -25 -5 -24 Q1 -30 6 -24 Q13 -24 11 -17 C15 -12 7 -2 0 3Z"
          fill={['currentColor','var(--inner)','var(--heart)'][layer]} stroke="#174c3760"/>
        <path d="M0 -2 Q-2 -13 1 -21 M0 -9 L-6 -15 M0 -12 L6 -17" stroke="#f6ffce90" fill="none"/>
      </g>)}
    </g>)}
  </svg>
}

export default function GrowTracker(){
  const [data,setData]=useState<Journal>()
  const [chosen,setChosen]=useState<Slot[]>([])
  const [id,setId]=useState<number>()
  const [mode,setMode]=useState<'view'|'edit'|'harvest'|'remove'|'delete'|'layout'>('view')
  const [error,setError]=useState('')
  const [busy,setBusy]=useState(false)
  const [notice,setNotice]=useState('')
  const panel=useRef<HTMLElement>(null)

  useEffect(()=>{
    const ctrl=new AbortController()
    fetch(endpoint,{cache:'no-store',signal:AbortSignal.any([ctrl.signal,AbortSignal.timeout(10000)])})
      .then(async r=>{ if(!r.ok) throw Error();const d=await r.json();if(!ctrl.signal.aborted)setData(d) })
      .catch(()=>{if(!ctrl.signal.aborted)setError('Could not load the grow journal. Check the farm server and reload.')})
    return ()=>ctrl.abort()
  },[])
  if(!data)return <FarmWorkspace view="grows" title="Grow tracker" description="Plantings and harvests">
    <p role="status">{error||'Loading the tent map…'}</p>{error&&<a href="/?view=grows">Reload</a>}
  </FarmWorkspace>
  const {plants,today,version}=data
  const active=plants.filter(p=>!p.ended)
  const archived=plants.filter(p=>p.ended).reverse()
  const slots=data.rows.flatMap((n,r)=>Array.from({length:n},(_,i)=>({row:r+1,hole:i+1})))
  const selected=plants.find(p=>p.id===id)
  const occupied=(s:Slot)=>active.find(p=>pos(p)===pos(s))
  const picks=plants.flatMap(p=>p.picks.map(h=>({...h,p}))).sort((a,b)=>b.date.localeCompare(a.date))
  const varieties=[...new Set(plants.map(p=>p.variety))].sort()
  const adding=chosen.length>0
  const editing=mode==='edit'
  const harvesting=mode==='harvest'
  const ending=mode==='remove'
  const deleting=mode==='delete'
  const entry=editing?selected:undefined

  function reset(){
    setChosen([]);setId(undefined);setMode('view');setError('');setNotice('')
  }
  function inspect(p:Plant){
    reset();setId(p.id)
    requestAnimationFrame(()=>panel.current?.scrollIntoView({block:'nearest'}))
  }
  function choose(s:Slot){
    const plant=occupied(s)
    if(plant){ inspect(plant);return }
    setId(undefined);setMode('view');setError('');setNotice('')
    setChosen(prev=>prev.some(t=>pos(t)===pos(s))?prev.filter(t=>pos(t)!==pos(s)):[...prev,s])
  }
  async function save(e:FormEvent<HTMLFormElement>){
    e.preventDefault()
    if(busy)return
    const form=new FormData(e.currentTarget)
    const text=(k:string)=>String(form.get(k)??'')
    const action=adding?'plant':mode
    const change=deleting?{version,action,id}:{version,action,id,rows:mode==='layout'?rows.map(r=>Number(text(r))):undefined,
      slots:editing?slots.filter(s=>pos(s)===text('slot')):chosen,
      variety:text('variety'),planted:text('planted')||undefined,days:Number(text('days')),notes:text('notes'),
      pick:ending?{date:text('date')}:harvesting?{date:text('date'),quantity:Number(text('quantity')),unit:text('unit'),grams:Number(text('grams'))}:undefined,
      finish:form.has('finish')}
    setBusy(true);setError('')
    try{
      const response=await fetch(endpoint,{method:'POST',headers:{'Content-Type':'application/json','X-Farm-Local':'grow-tracker'},
        body:JSON.stringify(change),signal:AbortSignal.timeout(10000)})
      if(!response.ok){
        setError([400,409].includes(response.status)?(await response.text()).trim():'Could not save. Check your session and reload.')
        return
      }
      const next:Journal=await response.json()
      setData(next);reset()
      if(deleting){
        setNotice('Planting deleted.')
        return
      }
      setId(adding?next.plants.at(-1)?.id:id)
      setNotice(adding?'Planted '+chosen.length+' slot'+(chosen.length===1?'':'s')+'.':harvesting?'Harvest saved.':ending?'Slot cleared. History kept.':'Changes saved.')
    }catch{setError('Save could not be confirmed. Reload to check before trying again.')}
    finally{setBusy(false)}
  }
  const summary=active.length+' of '+slots.length+' planted'
  return <FarmWorkspace view="grows" title="Grow tracker" description="Track each planting from its first day in the tent to its final harvest."
    status={<strong className="tag">{summary}</strong>}>
    <div className="gt">
    <div className="gt-grid">
      <section className="gt-card gt-map" aria-label="Tent map">
        <div className="gt-head"><h2>Tent map</h2><button disabled={busy} onClick={()=>{reset();setMode('layout')}}>Edit rows</button></div>
        <p>Facing the tent, select one or more empty slots to plant. Select a plant to see its record.</p>
        <div className="gt-bed">
        {data.rows.map((size,r)=><div key={r} className="gt-row">
          <div className="gt-rowname"><b>Row {r+1}</b> {rows[r]} <span>{active.filter(p=>p.row===r+1).length} / {size}</span></div>
          <div className="gt-slots">{slots.filter(s=>s.row===r+1).map(s=>{
            const p=occupied(s)
            const checked=!!(p?p.id===id:chosen.some(t=>pos(t)===pos(s)))
            const label=place(s)+' · '+(p?p.variety:'Empty')
            return <button type="button" disabled={busy} key={s.hole} aria-label={label} title={label} aria-pressed={checked}
              onClick={()=>choose(s)} className={'gt-hole'+(p?' planted':'')}>
              {p?<Lettuce name={p.variety}/>:<span aria-hidden="true">{checked?'✓':'+'}</span>}
              <b>{s.hole}</b>{p&&<small>{p.variety}</small>}
            </button>
          })}</div>
        </div>)}
        </div>
        <div className="gt-head gt-front"><span>Front of tent</span>
          {adding?<button disabled={busy} onClick={()=>panel.current?.scrollIntoView({block:'start'})}>Plant selected ({chosen.length}) ↓</button>:<span>{slots.length-active.length} empty slots</span>}
        </div>
      </section>
      <section className="gt-card gt-info" ref={panel} aria-label="Plant details">
        {notice&&<p role="status" className="gt-good">{notice}</p>}
        {error&&<p role="alert" className="gt-error">{error} <a href="/?view=grows">Reload</a></p>}
        {deleting&&selected?
          <form key="delete" onSubmit={save}>
            <h2>Delete planting?</h2>
            <p><strong>{selected.variety}</strong> · {place(selected)} · Planted {date(selected.planted)}</p>
            <p>This permanently deletes the planting and its notes. Shared photos and readings stay in the archive.</p>
            {!selected.ended&&<p>To free the slot and keep the history, cancel and choose <strong>Clear slot</strong>.</p>}
            <fieldset disabled={busy}>
              {selected.picks.length>0&&<label className="gt-check"><input type="checkbox" required/>
                Also delete {selected.picks.length} recorded {selected.picks.length===1?'harvest':'harvests'} and update harvest totals.
              </label>}
              <div className="gt-actions">
                <button type="button" autoFocus onClick={()=>{setMode('view');setError('')}}>Cancel</button>
                <button className="gt-danger" type="submit">{busy?'Deleting…':'Delete permanently'}</button>
              </div>
            </fieldset>
          </form>
        :mode==='layout'||adding||editing||harvesting||ending?
          <form key={mode} onSubmit={save}>
            <h2>{adding?'New planting':editing?'Edit planting':harvesting?'Record harvest':ending?'Clear this slot?':'Row sizes'}</h2>
            <fieldset disabled={busy}>
            {mode==='layout'?<>
              <p>Slots are numbered from left to right. Row 1 is at the back.</p>
              {rows.map((r,i)=><label key={r}>Row {i+1} · {r}<input name={r} type="number" required min="1" max="24" defaultValue={data.rows[i]}/></label>)}
            </>:adding||editing?<>
              {adding?<p>{chosen.map(place).join(', ')}</p>:<label>Slot<select name="slot" defaultValue={pos(entry!)}>
                {slots.filter(s=>!occupied(s)||occupied(s)?.id===id).map(s=><option key={pos(s)} value={pos(s)}>{place(s)}</option>)}
              </select></label>}
              <label>Variety<input name="variety" list="gt-names" defaultValue={entry?.variety} placeholder="e.g. Buttercrunch" maxLength={48} required/></label>
              <datalist id="gt-names">{varieties.map(v=><option key={v}>{v}</option>)}</datalist>
              <p>Visitors can see each active plant’s slot, variety, planting date, age and estimated harvest progress. Notes stay private.</p>
              <label>Planted on<input type="date" name="planted" required min="2000-01-01" max={today} defaultValue={entry?.planted||today}/></label>
              <label>Estimated days to harvest<input type="number" name="days" required min={1} max={730} defaultValue={entry?.days??45}/></label>
              <p>Adjust the estimate for your variety, counting from the planting date.</p>
              <label>Private notes<textarea name="notes" defaultValue={entry?.notes} maxLength={500} rows={2}/></label>
            </>:<>
              <p>{selected?.variety} · {place(selected!)}</p>
              <label>{ending?'Removal date':'Harvest date'}<input name="date" type="date" required min={selected?.picks.at(-1)?.date||selected?.planted} max={today} defaultValue={today}/></label>
              {ending?<p>End this planting without recording another harvest. Its history will be kept.</p>:<>
                <label>Quantity<input type="number" name="quantity" defaultValue={1} min={1} max={10000} required/></label>
                <label>Unit<select name="unit"><option value="heads">Heads</option><option value="leaves">Leaves</option><option value="bunches">Bunches</option></select></label>
                <label>Weight in grams (optional)<input type="number" name="grams" min="0" step="0.1" max="100000"/></label>
                <label className="gt-check"><input name="finish" type="checkbox"/>Final harvest — free this slot</label>
              </>}
            </>}
            <div className="gt-actions"><button className="gt-primary" type="submit">{busy?'Saving…':adding?'Save planting':harvesting?'Save harvest':ending?'Clear slot':'Save changes'}</button>
            <button type="button" onClick={()=>{setMode('view');setChosen([]);setError('')}}>Cancel</button></div>
            </fieldset>
          </form>
        :selected?<>
          <div className="gt-head"><h2>{selected.variety}</h2><button onClick={reset}>Close</button></div>
          <p>{place(selected)} · Planted {date(selected.planted)}</p>
          <div className="gt-growth"><b>{age(selected,today)} {age(selected,today)===1?'day':'days'} {selected.ended?'in the tent':'old'}</b>
            <progress value={Math.min(age(selected,today),selected.days)} max={selected.days} aria-label="Estimated harvest progress"/>
            <span>{selected.ended?'Ended '+date(selected.ended):'Estimated harvest '+date(due(selected))}</span>
          </div>
          {selected.notes&&<p className="gt-notes">{selected.notes}</p>}
          {!selected.ended&&<div className="gt-actions">
            <button className="gt-primary" onClick={()=>setMode('harvest')}>Record harvest</button>
            <button onClick={()=>setMode('edit')}>Edit</button><button onClick={()=>setMode('remove')}>Clear slot</button>
          </div>}
          <p>{selected.picks.length} {selected.picks.length===1?'harvest':'harvests'} recorded · {selected.picks.reduce((n,h)=>n+h.grams,0).toLocaleString()} g logged</p>
          <div className="gt-actions">
            <button onClick={()=>document.getElementById('gt-timeline')?.scrollIntoView({block:'start'})}>Photos & conditions ↓</button>
            <button className="gt-delete" onClick={()=>{setNotice('');setMode('delete')}}>Delete planting</button>
          </div>
        </>:<>
          <h2>Harvest outlook</h2>
          {active.length===0?<div className="gt-start"><Lettuce name="Green"/><h3>Start with any slot</h3>
            <p>Add the plants already in your tent using their original planting dates. Leave the other holes empty.</p></div>:
            [...active].sort((a,b)=>due(a).localeCompare(due(b))).map(p=>
              <button key={p.id} className="gt-crop" onClick={()=>inspect(p)}>
                <Lettuce name={p.variety}/><span><b>{p.variety}</b><small>{place(p)} · {age(p,today)} {age(p,today)===1?'day':'days'}</small>
                <progress value={Math.min(age(p,today),p.days)} max={p.days} aria-label="Estimated harvest progress"/></span>
                <small>{due(p)<=today?'Due':date(due(p))}</small>
              </button>)}
        </>}
      </section>
    </div>
    {mode==='view'&&selected&&<GrowTimeline key={selected.id+'-'+version} id={selected.id} name={selected.variety}/>}
    <section className="gt-card gt-history" aria-label="Harvest history">
      <div className="gt-head"><h2>Harvest history</h2>
      <span>{picks.length} {picks.length===1?'harvest':'harvests'} · {picks.reduce((x,h)=>x+h.grams,0).toLocaleString()} g logged</span></div>
      {!picks.length&&<p>Dates, quantities and weights will appear here after your first harvest.</p>}
      {picks.map((h,i)=><button disabled={busy} key={i} className="gt-event" onClick={()=>inspect(h.p)}>
        <span>{date(h.date)}</span><b>{h.p.variety}</b><span>{place(h.p)}</span>
        <span>{h.quantity} {h.quantity===1?h.unit.slice(0,-1):h.unit}{h.grams>0?' · '+h.grams+' g':''}</span>
      </button>)}
      {archived.length>0&&<details><summary>Past plantings ({archived.length})</summary>
        {archived.map(p=><button className="gt-event" disabled={busy} key={p.id} onClick={()=>inspect(p)}>
          <span>{date(p.planted)}</span><b>{p.variety}</b><span>{place(p)}</span>
          <span>{p.reason==='harvest'?'Harvested':'Removed'} {date(p.ended!)}</span>
        </button>)}
      </details>}
    </section>
    </div>
  </FarmWorkspace>
}
