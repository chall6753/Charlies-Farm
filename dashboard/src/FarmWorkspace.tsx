import type { ReactNode } from 'react'
import { Icon } from './SensorPanels'

const pages = [
  { view: 'telemetry', label: 'Overview', icon: 'grid' },
  { view: 'wifi-outlets', label: 'Outlet controls', icon: 'plug' },
  { view: 'rules', label: 'Rules', icon: 'check' },
  { view: 'camera', label: 'Grow Camera', icon: 'camera' },
] as const

export default function FarmWorkspace({ view, title, description, status, children }: {
  view: typeof pages[number]['view']
  title: string
  description: string
  status?: ReactNode
  children: ReactNode
}) {
  return <div className="app-shell live-workspace">
    <aside className="sidebar">
      <a className="brand" href="/?view=telemetry"><img src="/sprout.svg" alt="" width="45" height="45" />
        <span>Charlie’s Farm<small>HYDROPONICS WORKSPACE</small></span>
      </a>
      <p className="nav-label">LIVE WORKSPACE</p>
      <nav aria-label="Farm workspace">
        {pages.map(page => <a key={page.view} href={page.view === 'rules' ? '/?view=telemetry&tab=rules' : `/?view=${page.view}`}
          aria-current={view === page.view ? 'page' : undefined} className={view === page.view ? 'selected' : undefined}>
          <Icon name={page.icon} />{page.label}
        </a>)}
      </nav>
    </aside>
    <main>
      <header className="topbar">
        <span>Farm <span className="breadcrumb-separator">/</span> <strong>{pages.find(page => page.view === view)?.label}</strong></span>
        <span className="topbar-status">{status}</span>
      </header>
      <div className="page-content">
        <section className="page-heading"><div><h1>{title}</h1><p>{description}</p></div></section>
        {children}
      </div>
    </main>
  </div>
}
