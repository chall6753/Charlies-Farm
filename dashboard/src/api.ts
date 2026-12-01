/** Versioned HTTP boundary. Types come from OpenAPI; mutations are never retried.
 * A lost HTTP response is uncertain acceptance, so the UI must refresh state.
 * These paths cannot target a configurable device or external backend.
 */
import type { components } from './api-schema'
export type Snapshot = components['schemas']['Snapshot']
export type Command = components['schemas']['Command']
export type Reading = components['schemas']['Reading']
export type Point = components['schemas']['Point']
export type ScenarioID = components['schemas']['Scenario']['id']

async function request<T>(path: string, body?: unknown, signal?: AbortSignal): Promise<T> {
  const timeout = AbortSignal.timeout(3000)
  const response = await fetch(`/api/v1/${path}`, {
    method: body === undefined ? 'GET' : 'POST',
    headers: body === undefined ? undefined : { 'Content-Type': 'application/json' },
    body: body === undefined ? undefined : JSON.stringify(body),
    signal: signal ? AbortSignal.any([signal, timeout]) : timeout,
    cache: 'no-store',
  })
  const data = await response.json()
  if (!response.ok) throw new Error(data.error?.message ?? `API request failed (${response.status}).`)
  return data as T
}
export async function getState(signal?: AbortSignal): Promise<Snapshot> {
  const state = await request<Snapshot>('state', undefined, signal)
  // Refuse an accidental incompatible/live API instead of displaying actionable
  // controls from a response that violates this workspace's simulation boundary.
  if (state.mode !== 'simulation' || state.hardwareConnected !== false || state.dosing?.enabled !== false ||
      !state.dosing.journal || !state.dosing.preview || !state.climate || !Array.isArray(state.readings) || !Array.isArray(state.outlets) || !Array.isArray(state.events)) {
    throw new Error('API safety contract mismatch. Controls are unavailable.')
  }
  return state
}
export const sendCommand = (action: Command['action'], outletId?: number) => request('commands', {
  requestId: crypto.randomUUID(), action, ...(outletId === undefined ? {} : { outletId }),
})
export const selectScenario = (id: ScenarioID) => request('scenario', { id })
export const resetSimulation = () => request('reset', {})
