// React owns presentation only; all simulation state and command decisions live
// in Go. StrictMode also exercises effect cleanup during local development.
import React from 'react'
import { createRoot } from 'react-dom/client'
import App from './App'
import DeviceTelemetry from './DeviceTelemetry'
import WifiOutletTest from './WifiOutletTest'
import './styles.css'
const view = new URLSearchParams(window.location.search).get('view')
const page = view === 'wifi-outlets' ? <WifiOutletTest /> : view === 'telemetry' ? <DeviceTelemetry /> : <App />
createRoot(document.getElementById('root')!).render(<React.StrictMode>{page}</React.StrictMode>)
