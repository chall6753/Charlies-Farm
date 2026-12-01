import { useEffect, useState } from 'react'

interface CameraStatus {
  liveEnabled: boolean
  archiveEnabled: boolean
  dates: string[]
}

const photoURL = (date: string) => '/api/camera/' + encodeURIComponent(date) + '.jpg'

export default function GrowCamera() {
  const [camera, setCamera] = useState<CameraStatus>()
  const [unavailable, setUnavailable] = useState(false)
  const [playing, setPlaying] = useState(false)
  const [firstDate, setFirstDate] = useState('')
  const [secondDate, setSecondDate] = useState('')

  useEffect(() => {
    const controller = new AbortController()
    let timer: ReturnType<typeof setTimeout>

    async function refresh() {
      try {
        const response = await fetch('/api/camera', { signal: controller.signal })
        if (!response.ok) throw new Error('Camera status unavailable')
        setCamera(await response.json() as CameraStatus)
        setUnavailable(false)
      } catch {
        if (!controller.signal.aborted) setUnavailable(true)
      } finally {
        if (!controller.signal.aborted) timer = setTimeout(() => void refresh(), 30000)
      }
    }

    void refresh()
    return () => { controller.abort(); clearTimeout(timer) }
  }, [])

  const dates = camera?.dates ?? []
  const [latest, previous] = dates
  const before = dates.includes(firstDate) ? firstDate : previous
  const after = dates.includes(secondDate) ? secondDate : latest

  return (
    <section className="panel grow-camera" id="grow-camera" aria-labelledby="grow-camera-title">
      <div className="panel-heading">
        <h2 id="grow-camera-title">Grow Camera</h2>
        {camera?.liveEnabled && (
          <button type="button" className="button subtle" aria-expanded={playing} onClick={() => setPlaying(!playing)}>
            {playing ? 'Close live view' : 'Open live view'}
          </button>
        )}
      </div>
      {unavailable && <p role="status">Camera status is temporarily unavailable.</p>}
      {!camera && !unavailable && <p>Checking camera setup...</p>}
      {camera && !camera.liveEnabled && <p>Live view needs a Reolink camera and the local stream service.</p>}
      {camera?.liveEnabled && playing && (
        <iframe title="Grow Camera live view" src="http://127.0.0.1:1984/stream.html?src=grow&mode=mse" allow="autoplay; fullscreen" />
      )}
      {camera && dates.length < 2 && (
        latest ? (
          <figure className="grow-camera-latest">
            <img src={photoURL(latest)} alt={`Grow tray on ${latest}`} loading="lazy" />
            <figcaption>Latest photo · {latest}. A second capture unlocks date comparison.</figcaption>
          </figure>
        ) : (
          <p>{camera.archiveEnabled ? 'Waiting for the first daily photo.' : 'Configure the daily photo archive to start tracking growth.'}</p>
        )
      )}
      {before && after && (
        <>
          <p className="subtitle">Latest daily photo · {latest}</p>
          <div className="grow-camera-comparison">
            <figure>
              <label htmlFor="growth-first-date">First photo</label>
              <select id="growth-first-date" value={before} onChange={event => setFirstDate(event.target.value)}>
                {dates.map(date => <option key={date}>{date}</option>)}
              </select>
              <img src={photoURL(before)} alt={`Grow tray on ${before}`} loading="lazy" />
            </figure>
            <figure>
              <label htmlFor="growth-second-date">Second photo</label>
              <select id="growth-second-date" value={after} onChange={event => setSecondDate(event.target.value)}>
                {dates.map(date => <option key={date}>{date}</option>)}
              </select>
              <img src={photoURL(after)} alt={`Grow tray on ${after}`} loading="lazy" />
            </figure>
          </div>
        </>
      )}
    </section>
  )
}
