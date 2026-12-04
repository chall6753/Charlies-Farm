import { useEffect, useRef, useState } from 'react'
import type { FormEvent } from 'react'
import { Icon } from './SensorPanels'

const endpoint = '/api/v1/wifi-outlets?settings=rules'
const groups = [
  ['Nutrients and pH', 'flask', [
    ['ecLow', 'Nutrients below (µS/cm)', 1, 10000, 1],
    ['phLow', 'Hold at or below pH', 0, 14, 100],
    ['phHigh', 'pH Down at or above', 0, 14, 100],
  ]],
  ['Heater · Outlet 1', 'temperature', [
    ['heatOn', 'On at or below (°C)', 0, 50, 10],
    ['heatOff', 'Off at or above (°C)', 0, 50, 10],
  ]],
  ['Light · Outlet 3 · Mountain time', 'clock', [
    ['lightOn', 'Lights on', 0, 1439, 0],
    ['lightOff', 'Lights off', 0, 1439, 0],
  ]],
  ['Fan · Outlet 4', 'wave', [
    ['fanOn', 'On at temperature (°C)', 0, 50, 10],
    ['fanOff', 'Clear at temperature (°C)', 0, 50, 10],
    ['humidityOn', 'On at humidity (%)', 0, 100, 10],
    ['humidityOff', 'Clear at humidity (%)', 0, 100, 10],
  ]],
] as const

type Settings = {
  values: Record<string, number>
  version: string
  applied: boolean
  online: boolean
  controllerSeen: boolean
  saved: boolean
}
type Edits = { original: Settings; fields: Record<string, string> }

function format(settings: Settings) {
  const fields: Record<string, string> = {}
  for (const [, , group] of groups) {
    for (const [key, , , , scale] of group) {
      const value = settings.values[key]
      fields[key] = scale ? String(value / scale)
        : [Math.floor(value / 60), value % 60].map(part => String(part).padStart(2, '0')).join(':')
    }
  }
  return fields
}

function controllerStatus(settings?: Settings) {
  if (!settings) return 'Settings unavailable'
  if (settings.online && settings.applied) return 'Confirmed by ESP32'
  if (settings.controllerSeen) return settings.online ? 'Waiting for ESP32 confirmation' : 'Controller confirmation offline'
  return settings.saved ? 'Saved · waiting for compatible ESP32' : 'Wi-Fi settings require the ESP32 USB update'
}

export default function RuleEditor() {
  const [current, setCurrent] = useState<Settings>()
  const [edits, setEdits] = useState<Edits>()
  const [error, setError] = useState('')
  const [saving, setSaving] = useState(false)
  const revision = useRef(0)

  useEffect(() => {
    const controller = new AbortController()
    let timer: ReturnType<typeof setTimeout>
    async function poll() {
      const sequence = revision.current
      try {
        const response = await fetch(endpoint, {
          cache: 'no-store', signal: AbortSignal.any([controller.signal, AbortSignal.timeout(4000)]),
        })
        if (!response.ok) throw Error()
        const data: Settings = await response.json()
        if (!controller.signal.aborted && sequence === revision.current) setCurrent(data)
      } catch {
        if (!controller.signal.aborted && sequence === revision.current) setCurrent(undefined)
      } finally {
        if (!controller.signal.aborted) timer = setTimeout(poll, 3000)
      }
    }
    void poll()
    return () => {
      controller.abort()
      clearTimeout(timer)
    }
  }, [])

  const draft = edits?.fields ?? (current ? format(current) : {})
  const conflict = !!edits && !!current && edits.original.version !== current.version
  const canSave = !!current && !saving && !conflict && (!!edits || !current.saved)

  function edit(key: string, value: string) {
    if (!current) return
    const original = edits?.original ?? current
    const initial = format(original)
    const fields = { ...draft, [key]: value }
    const changed = Object.keys(fields).some(name => fields[name] !== initial[name])
    setEdits(changed ? { original, fields } : undefined)
    setError('')
  }

  async function save(event: FormEvent) {
    event.preventDefault()
    if (!current || !canSave) return
    const values: Record<string, number> = {}
    for (const [, , group] of groups) {
      for (const [key, , , , scale] of group) {
        if (scale) values[key] = Math.round(Number(draft[key]) * scale)
        else {
          const [hours, minutes] = draft[key].split(':').map(Number)
          values[key] = hours * 60 + minutes
        }
      }
    }
    revision.current++
    setSaving(true)
    setError('')
    try {
      const response = await fetch(endpoint, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json', 'X-Farm-Local': 'outlet-test' },
        body: JSON.stringify({ previous: edits?.original.version ?? current.version, values }),
      })
      const data = await response.json()
      if (!response.ok) throw Error(data.error?.message || 'Save failed.')
      revision.current++
      setCurrent(data)
      setEdits(undefined)
    } catch (cause) {
      setError(cause instanceof Error ? cause.message : 'Save failed.')
    } finally {
      setSaving(false)
    }
  }

  return <form className="operator-rules" onSubmit={save} aria-labelledby="rules-editor-title">
    <div className="operator-rule-bar">
      <div><h2 id="rules-editor-title">Thresholds and schedules</h2>
        <p>Save your changes to send updated rules to the controller.</p></div>
      <span role="status" aria-label="Controller rule status" className={`tag ${current?.online && current.applied ? 'green' : 'neutral'}`}>
        {controllerStatus(current)}
      </span>
    </div>
    <div className="operator-rule-grid">
      {groups.map(([title, icon, group]) => <section className="operator-rule-group" key={title}>
        <div className="operator-rule-heading">
          <span className="operator-icon"><Icon name={icon} /></span><h3>{title}</h3>
        </div>
        <div className="operator-fields">{group.map(([key, label, min, max, scale]) => <label key={key}>{label}
          <input required disabled={!current || saving} type={scale ? 'number' : 'time'}
            min={scale ? min : undefined} max={scale ? max : undefined} step={scale ? 1 / scale : 60}
            value={draft[key] ?? ''} onChange={event => edit(key, event.target.value)} />
        </label>)}</div>
      </section>)}
    </div>
    <div className="operator-rule-footer">
      <div className="operator-draft-status" role="status" aria-label="Draft status">
        {conflict ? 'Saved rules changed during this edit. Discard your draft to load the latest rules.'
          : edits ? 'Unsaved changes' : current?.saved ? 'No unsaved changes'
          : current ? 'Showing default rules' : 'Waiting for saved rules'}
      </div>
      <div className="operator-actions">
        {edits && <button type="button" className="button subtle" disabled={saving || !current}
          onClick={() => { setEdits(undefined); setError('') }}>Discard changes</button>}
        <button type="submit" className="button primary" disabled={!canSave}>{saving ? 'Saving…' : 'Save rules'}</button>
      </div>
    </div>
    {error && <p role="alert" className="operator-caution">{error}</p>}
  </form>
}
