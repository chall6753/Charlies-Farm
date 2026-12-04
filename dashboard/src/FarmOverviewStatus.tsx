import { useEffect, useState } from 'react'
import { automationStatus, dosingStatus, endpoint, loads, outletStatus } from './outletStatus'
import ControlSignal from './ControlSignal'
import type { OutletView } from './outletStatus'
import { Icon } from './SensorPanels'

export default function FarmOverviewStatus() {
  const [view, setView] = useState<OutletView>()
  useEffect(() => {
    const controller = new AbortController()
    let timer: ReturnType<typeof setTimeout>
    async function refresh() {
      try {
        const response = await fetch(endpoint, {
          cache: 'no-store', signal: AbortSignal.any([controller.signal, AbortSignal.timeout(3500)]),
        })
        if (!response.ok) throw new Error()
        const next: OutletView = await response.json()
        if (!controller.signal.aborted) setView(next)
      } catch {
        if (!controller.signal.aborted) setView(undefined)
      } finally {
        if (!controller.signal.aborted) timer = setTimeout(refresh, 2500)
      }
    }
    void refresh()
    return () => { controller.abort(); clearTimeout(timer) }
  }, [])

  const mode = view?.online === false ? 'offline' : view?.automationMode
  return <section className="panel overview-automation" aria-labelledby="overview-automation">
    <div className="panel-heading"><h2 id="overview-automation">Automation</h2>
      <ControlSignal status={automationStatus(mode)} />
    </div>
    <dl className="state-list overview-states">
      {loads.map(({ id, name, icon }) => <div key={id}>
        <dt><Icon name={icon} size={16} />{name}</dt>
        <dd><ControlSignal status={outletStatus(view, id)} /></dd>
      </div>)}
      <div><dt><Icon name="flask" size={16} />Dosing</dt><dd><ControlSignal status={dosingStatus(view)} /></dd></div>
    </dl>
    <a className="overview-link" href="/?view=wifi-outlets">Manage outlets <Icon name="arrow" size={16} /></a>
  </section>
}
