// React owns presentation only; all simulation state and command decisions live
// in Go. StrictMode also exercises effect cleanup during local development.
import './styles.css'
import './private-workspace.css'
import React from 'react'
import { createRoot } from 'react-dom/client'
import App from './App'
import DeviceTelemetry from './DeviceTelemetry'
import WifiOutletTest from './WifiOutletTest'
import AdminGrowCamera from './AdminGrowCamera'
import FarmRules from './FarmRules'
import GrowTracker from './GrowTracker'
const params = new URLSearchParams(window.location.search)
const view = params.get('view')
const page = view === 'grows' ? <GrowTracker /> : view === 'telemetry' && params.get('tab') === 'rules' ? <FarmRules /> : view === 'wifi-outlets' ? <WifiOutletTest /> : view === 'telemetry' ? <DeviceTelemetry /> : view === 'camera' ? <AdminGrowCamera /> : <App />
createRoot(document.getElementById('root')!).render(<React.StrictMode>{page}</React.StrictMode>)
