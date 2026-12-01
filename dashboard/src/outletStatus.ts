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
  signout?: boolean
}
export const automationStatus = {
  offline: 'Controller offline',
  paused: 'Automation paused',
  starting: 'Waiting for Uno acknowledgment',
  running: 'Automation running',
  'clock-invalid': 'Automation paused. Set the ESP32 clock.',
}

export const dosingStatus = (view?: OutletView) => !view?.online ? 'Status unavailable' :
  view.dosingReview ? 'Review required' : view.dosingWaitingForEc ? 'Waiting for EC' : view.dosingArmed ? 'Armed' : 'Disarmed'

export function commandedOutlet(view: OutletView | undefined, id: number) {
  return !view?.online || view.commandedMask === undefined ? undefined : Boolean(view.commandedMask & (1 << (id - 1)))
}
