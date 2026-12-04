import { useEffect, useRef, useState } from 'react'
import FarmWorkspace from './FarmWorkspace'
import { Icon } from './SensorPanels'
import './farm-records.css'

const cameraURL = '/assets/grow-camera/live.mp4'

function mediaEvent(target: EventTarget, name: string, signal: AbortSignal) {
  return new Promise<void>((resolve, reject) => {
    signal.throwIfAborted()
    const listeners = new AbortController()
    const finish = (error?: unknown) => {
      listeners.abort()
      signal.removeEventListener('abort', abort)
      if (error) reject(error)
      else resolve()
    }
    const abort = () => finish(signal.reason)
    signal.addEventListener('abort', abort, { once: true })
    target.addEventListener(name, () => finish(), { once: true, signal: listeners.signal })
    target.addEventListener('error', () => finish(new Error('The browser could not decode the camera feed.')),
      { once: true, signal: listeners.signal })
  })
}

export default function AdminGrowCamera() {
  const [open, setOpen] = useState(() => new URLSearchParams(window.location.search).get('live') === '1')
  const [status, setStatus] = useState(open ? 'Connecting…' : '')
  const [error, setError] = useState('')
  const [moving, setMoving] = useState(false)
  const [moveStatus, setMoveStatus] = useState('')
  async function move(direction: string) {
    setMoving(true)
    setMoveStatus(direction === 'recall' ? 'Returning to grow view…' : 'Moving ' + direction + '…')
    try {
      const response = await fetch('/api/v1/camera/move', {
        method: 'POST', headers: {'X-Farm-Camera':'move'}, body:direction,
        signal: AbortSignal.timeout(10000)
      })
      if (response.status === 401) throw Error('Sign in again to move the camera.')
      if (!response.ok) throw Error('Camera did not acknowledge the move. Try again.')
      setMoveStatus(direction === 'recall' ? 'Grow view requested.' : 'Moved ' + direction + '.')
    } catch (failure) {
      setMoveStatus(failure instanceof Error ? failure.message : 'Camera control is unavailable.')
    } finally {setMoving(false)}
  }
  const videoRef = useRef<HTMLVideoElement>(null)

  useEffect(() => {
    const address = new URL(window.location.href)
    if (address.searchParams.has('live')) {
      address.searchParams.delete('live')
      window.history.replaceState(null, '', address)
    }
    const video = videoRef.current
    if (!open || !video) return
    const controller = new AbortController()
    const { signal } = controller
    let url: string | undefined
    const timeout = setTimeout(() => controller.abort(new Error('The camera did not start. Check the camera and try again.')), 15000)
    const playing = () => {
      clearTimeout(timeout)
      setStatus('Live')
    }
    video.addEventListener('playing', playing, { signal })
    video.addEventListener('error', () => controller.abort(new Error('The browser could not play the camera feed.')), { signal })

    async function watch(player: HTMLVideoElement) {
      try {
        const managed = (window as Window & { ManagedMediaSource?: typeof MediaSource }).ManagedMediaSource
        const Media = managed ?? window.MediaSource
        if (!Media) throw new Error('This browser does not support the live player.')
        const media = new Media()
        url = URL.createObjectURL(media)
        const ready = mediaEvent(media, 'sourceopen', signal)
        player.src = url
        await ready
        const response = await fetch(cameraURL, { cache: 'no-store', signal })
        if (response.status === 401 || response.status === 403) throw new Error('Sign in again to open the camera.')
        if (!response.ok || !response.body) throw new Error('The camera feed is unavailable. Check the camera and try again.')
        const type = response.headers.get('Content-Type')
        if (!type?.startsWith('video/mp4') || !Media.isTypeSupported(type)) {
          throw new Error('This browser does not support the camera video format.')
        }
        const buffer = media.addSourceBuffer(type)
        const reader = response.body.getReader()
        for (;;) {
          const { done, value } = await reader.read()
          signal.throwIfAborted()
          if (done) throw new Error('The live feed ended. Open it again to reconnect.')
          if (buffer.buffered.length && player.currentTime - buffer.buffered.start(0) > 30) {
            const trimmed = mediaEvent(buffer, 'updateend', signal)
            buffer.remove(0, player.currentTime - 10)
            await trimmed
          }
          const appended = mediaEvent(buffer, 'updateend', signal)
          buffer.appendBuffer(value)
          await appended
        }
      } catch (reason) {
        const failure = signal.aborted ? signal.reason : reason
        if (failure instanceof DOMException && failure.name === 'AbortError') return
        setError(failure instanceof Error ? failure.message : 'The live feed could not be opened.')
        setOpen(false)
      }
    }
    void watch(video)
    return () => {
      controller.abort()
      clearTimeout(timeout)
      video.removeAttribute('src')
      video.load()
      if (url) URL.revokeObjectURL(url)
    }
  }, [open])

  function toggle() {
    setError('')
    setMoveStatus('')
    setStatus(open ? '' : 'Connecting…')
    setOpen(!open)
  }

  return <FarmWorkspace view="camera" title="Grow camera" description="Private, on-demand video from the grow tent.">
    <section className="panel admin-camera farm-camera" aria-labelledby="admin-camera-title">
      <div className="panel-heading">
        <h2 id="admin-camera-title">Live view</h2>
        <button className={`button ${open ? 'subtle' : 'primary'}`} type="button" onClick={toggle} aria-expanded={open} aria-controls="grow-viewfinder">
          {open ? 'Close live view' : 'Open live view'}
        </button>
      </div>
      {open ? <div id="grow-viewfinder" className="admin-camera-screen">
        <video ref={videoRef} aria-label="Live grow tent video" autoPlay muted playsInline controls disableRemotePlayback />
        <span className={`tag ${status === 'Live' ? 'green' : 'neutral'}`} role="status">{status}</span>
      </div> : <div id="grow-viewfinder" className="admin-camera-placeholder">
        <span className="camera-viewfinder-mark"><Icon name="camera" size={34} /></span>
        <strong>Camera on standby</strong>
        <p>Open the live view to start streaming.</p>
      </div>}
      {error && <p className="alert warning" role="alert">{error}</p>}
      {open && <fieldset className="camera-movement" disabled={moving || status !== 'Live'}>
        <legend>Pan and tilt</legend>
        <div className="camera-control-deck">
          <div className="camera-directions">
            {(['up','left','right','down'] as const).map(direction =>
              <button type="button" className={'button subtle camera-' + direction} key={direction}
                aria-label={'Move camera ' + direction} onClick={() => void move(direction)}>
                {{up:'↑',left:'←',right:'→',down:'↓'}[direction]}
              </button>)}
          </div>
          <div className="camera-recall">
            <button type="button" className="button subtle" onClick={() => void move('recall')}>Return to grow view</button>
            <p>Uses the saved position for grow photos.</p>
          </div>
        </div>
        <small role="status">{moveStatus}</small>
      </fieldset>}
    </section>
  </FarmWorkspace>
}
