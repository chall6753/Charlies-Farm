import type { ControlStatus } from './outletStatus'

export default function ControlSignal({ status }: { status: ControlStatus }) {
  return <span className="control-signal" data-state={status.state}>
    <span className="control-lamp" aria-hidden="true" />
    {status.label}
  </span>
}
