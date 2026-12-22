import { useEffect, useState, type ReactNode } from 'react'
import { Icon } from './SensorPanels'
import { adminSession } from './useVisiblePoll'

const pages = [
  { view: 'telemetry', label: 'Overview', short: 'Overview', icon: 'grid', href: '/?view=telemetry' },
  { view: 'grows', label: 'Grow tracker', short: 'Plants', icon: 'leaf', href: '/?view=grows' },
  { view: 'wifi-outlets', label: 'Outlet controls', short: 'Outlets', icon: 'plug', href: '/?view=wifi-outlets' },
  { view: 'rules', label: 'Rules', short: 'Rules', icon: 'check', href: '/?view=telemetry&tab=rules' },
  { view: 'camera', label: 'Grow Camera', short: 'Camera', icon: 'camera', href: '/?view=camera' },
] as const

export default function FarmWorkspace({ view, title, description, status, children }: {
  view: typeof pages[number]['view']
  title: string
  description: string
  status?: ReactNode
  children: ReactNode
}) {
  const [session, setSession] = useState<'local' | 'signed-in' | 'expired'>('local')
  useEffect(() => {
    const controller = new AbortController()
    let managed = true
    let pending = false
    let timer: ReturnType<typeof setTimeout>
    async function checkSession() {
      if (!managed || pending || document.hidden) return
      clearTimeout(timer)
      pending = true
      try {
        const response = await fetch('/sprout.svg', { method: 'HEAD', cache: 'no-store',
          signal: AbortSignal.any([controller.signal, AbortSignal.timeout(5000)]) })
        if (controller.signal.aborted) return
        if (response.headers.get('X-Farm-Signout') === 'true') {
          if (response.status === 401) {
            managed = false
            adminSession.abort()
            setSession('expired')
          } else if (response.ok) setSession('signed-in')
        } else if (response.ok) managed = false
      } catch {
        // A connection failure alone says nothing about session validity.
      } finally {
        pending = false
        if (!controller.signal.aborted && managed) timer = setTimeout(checkSession, 60000)
      }
    }
    void checkSession()
    document.addEventListener('visibilitychange', checkSession)
    return () => {
      controller.abort()
      clearTimeout(timer)
      document.removeEventListener('visibilitychange', checkSession)
    }
  }, [])
  useEffect(() => {
    document.title = `${title} · Charlie’s Farm`
    document.querySelector('meta[name="description"]')?.setAttribute('content', description)
  }, [title, description])

  return <div className="live-workspace farm-shell">
    <a className="farm-skip" href="#farm-main">Skip to content</a>
    <header className="farm-bar">
      <div className="farm-bar-inner">
        <a className="farm-brand" href="/?view=telemetry"><img src="/sprout.svg" alt="" width="36" height="36" />
          <span>Charlie’s Farm</span>
        </a>
        <nav className="farm-nav" aria-label="Farm workspace">
          {pages.map(page => <a key={page.view} href={page.href} aria-label={page.label}
            aria-current={view === page.view ? 'page' : undefined}>
            <Icon name={page.icon} size={18} />
            <span className="farm-nav-full">{page.label}</span><span className="farm-nav-short">{page.short}</span>
          </a>)}
        </nav>
        <div className="farm-access">
          <span><Icon name="lock" size={14} />Private admin</span>
          {session === 'signed-in' && <form action="/sign-out" method="post"><button type="submit">Sign out</button></form>}
        </div>
      </div>
    </header>
    <main id="farm-main" className="farm-main" tabIndex={-1}>
      {session === 'expired' ? <section className="farm-session-ended" aria-labelledby="session-title">
        <h1 id="session-title">Your session has ended</h1>
        <p>Sign in again to return to this page.</p>
        <a className="button primary" href={pages.find(page => page.view === view)?.href}>Sign in again</a>
      </section> : <>
      <header className={`farm-page-head farm-page-head--${view}`}>
        <div className="farm-page-intro">
          <h1>{title}</h1>
          <p>{description}</p>
          {status && <div className="farm-connection">{status}</div>}
        </div>
      </header>
      {children}
      </>}
    </main>
  </div>
}
