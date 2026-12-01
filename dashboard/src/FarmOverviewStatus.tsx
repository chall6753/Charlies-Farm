import { useEffect, useState } from 'react'
import { automationStatus, commandedOutlet, dosingStatus, endpoint, loads } from './outletStatus'
import type { OutletView } from './outletStatus'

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

  return <section className="panel" aria-labelledby="overview-automation">
    <div className="panel-heading"><h2 id="overview-automation">Automation</h2>
      <span className={`tag ${view?.automationMode === 'running' ? 'green' : 'neutral'}`}>
        {view?.automationMode ? automationStatus[view.automationMode] : 'Status unavailable'}
      </span>
    </div>
    <dl className="state-list overview-states">
      {loads.map(({ id, name }) => {
        const on = commandedOutlet(view, id)
        return <div key={id}><dt>{name}</dt><dd>{on === undefined ? 'Unavailable' : on ? 'Commanded on' : 'Commanded off'}</dd></div>
      })}
      <div><dt>Dosing</dt><dd><span className={`tag ${view?.online && (view.dosingReview || view.dosingWaitingForEc) ? 'amber' : view?.online && view.dosingArmed ? 'green' : 'neutral'}`}>{dosingStatus(view)}</span></dd></div>
    </dl>
    <a className="button subtle" href="/?view=wifi-outlets">Manage outlets</a>
  </section>
}
