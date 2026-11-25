// React owns presentation only; all simulation state and command decisions live
// in Go. StrictMode also exercises effect cleanup during local development.
import React from 'react'
import { createRoot } from 'react-dom/client'
import App from './App'
import DeviceTelemetry from './DeviceTelemetry'
import './styles.css'
createRoot(document.getElementById('root')!).render(<React.StrictMode>{new URLSearchParams(window.location.search).get('view') === 'telemetry' ? <DeviceTelemetry /> : <App />}</React.StrictMode>)
