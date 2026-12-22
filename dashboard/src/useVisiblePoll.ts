import { useEffect, useEffectEvent, useRef } from 'react'

// Signing in again navigates to a new page. Stop even the readers mounted
// above FarmWorkspace when its session check reports expiry.
export const adminSession = new AbortController()

/**
 * Only visible admin tabs need live status. HTTPS goes through the hosted
 * Worker, while the loopback HTTP dashboard keeps its bench-test cadence.
 * The returned callback briefly speeds up reads after a user action.
 * Each read handles its own errors. Writes never enter this loop.
 */
export function useVisiblePoll(
  localMs: number, hostedMs: number, read: (signal: AbortSignal) => Promise<void>,
  onHide?: () => void,
) {
  const poll = useEffectEvent(read)
  const hide = useEffectEvent(() => onHide?.())
  const confirm = useRef<() => void>(() => {})
  const interval = location.protocol === 'https:' ? hostedMs : localMs

  useEffect(() => {
    let timer: ReturnType<typeof setTimeout>
    let active: AbortController | undefined
    let confirmUntil = 0

    function cancel() {
      clearTimeout(timer)
      active?.abort()
    }

    async function tick() {
      if (document.hidden || adminSession.signal.aborted) return
      const controller = new AbortController()
      active = controller
      try {
        await poll(controller.signal)
      } finally {
        if (!controller.signal.aborted && !document.hidden) {
          const delay = performance.now() < confirmUntil ? 500 : interval
          timer = setTimeout(tick, delay)
        }
      }
    }

    function visibilityChanged() {
      cancel()
      if (document.hidden) hide()
      else void tick()
    }

    confirm.current = () => {
      cancel()
      // Bound the fast window even when a device never acknowledges.
      confirmUntil = performance.now() + 8000
      if (!document.hidden && !adminSession.signal.aborted) timer = setTimeout(tick, 500)
    }
    adminSession.signal.addEventListener('abort', cancel)
    document.addEventListener('visibilitychange', visibilityChanged)
    void tick()
    return () => {
      confirm.current = () => {}
      adminSession.signal.removeEventListener('abort', cancel)
      document.removeEventListener('visibilitychange', visibilityChanged)
      cancel()
    }
  }, [interval])

  return () => confirm.current()
}
