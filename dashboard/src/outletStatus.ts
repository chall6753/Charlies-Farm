export const endpoint = '/api/v1/wifi-outlets'
export const loads = [{ id: 1, name: 'Water heater', icon: 'temperature' }, { id: 3, name: 'Grow light', icon: 'leaf' }, { id: 4, name: 'Fan', icon: 'wave' }]
export const statuses = {
  queued: 'Queued', sent: 'Sent to ESP32', acknowledged: 'Uno acknowledged',
  finished: 'Pulse ended', expired: 'Expired before dispatch',
  interrupted: 'Interrupted', cancelled: 'Stop requested',
}
export type OutletView = {
  online: boolean
  ready: boolean
  job: { id: string, outlet: number, status: keyof typeof statuses, acknowledged: boolean } | null
  automationMode?: 'offline' | 'paused' | 'starting' | 'running' | 'clock-invalid'
  commandedMask?: number
  dosingArmed?: boolean
  dosingReady?: boolean
  dosingReview?: boolean
  dosingWaitingForEc?: boolean
  automationOnly?: boolean
}
export type ControlStatus = {
  state: 'on' | 'off' | 'attention' | 'unknown'
  label: string
}

const unavailable: ControlStatus = { state: 'unknown', label: 'Status unavailable' }
const automationModes: Record<NonNullable<OutletView['automationMode']>, ControlStatus> = {
  offline: { state: 'unknown', label: 'Controller offline' },
  paused: { state: 'off', label: 'Automation paused' },
  starting: { state: 'attention', label: 'Waiting for Uno acknowledgment' },
  running: { state: 'on', label: 'Automation running' },
  'clock-invalid': { state: 'attention', label: 'Automation paused. Set the ESP32 clock.' },
}

export function automationStatus(mode: OutletView['automationMode']): ControlStatus {
  return mode ? automationModes[mode] ?? unavailable : unavailable
}

export function dosingStatus(view?: OutletView): ControlStatus {
  if (!view?.online || view.automationMode === 'offline') return unavailable
  if (view.dosingReview) return { state: 'attention', label: 'Review required' }
  if (view.dosingWaitingForEc) return { state: 'attention', label: 'Waiting for EC' }
  if (view.dosingArmed === true) return { state: 'on', label: 'Armed' }
  if (view.dosingArmed === false) return { state: 'off', label: 'Disarmed' }
  return unavailable
}

export function outletStatus(view: OutletView | undefined, id: number): ControlStatus {
  const mask = view?.commandedMask
  if (!view?.online || view.automationMode === 'offline' || typeof mask !== 'number' || !Number.isInteger(mask) || mask < 0 || mask > 15) {
    return { state: 'unknown', label: 'Unavailable' }
  }
  return mask & (1 << (id - 1))
    ? { state: 'on', label: 'Commanded on' }
    : { state: 'off', label: 'Commanded off' }
}
