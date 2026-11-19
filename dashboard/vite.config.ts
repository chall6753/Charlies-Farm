// Development stays on loopback. The browser uses relative API URLs in both
// Vite development (proxy) and the Go-served production build (same origin).
import { defineConfig } from 'vite'
import react from '@vitejs/plugin-react'
export default defineConfig({
  plugins: [react()],
  server: { host: '127.0.0.1', port: 5173, strictPort: true, proxy: { '/api': 'http://127.0.0.1:8080' } },
})
