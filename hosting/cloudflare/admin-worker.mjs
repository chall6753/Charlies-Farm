export default {
  async fetch(request, env) {
    const url = new URL(request.url)
    const reply = (message, status) => new Response(message, {
      status, headers: { 'Cache-Control': 'no-store', 'X-Content-Type-Options': 'nosniff' },
    })
    if (url.hostname !== env.ADMIN_HOST) return reply('Unknown operator address.', 404)
    const assertion = request.headers.get('Cf-Access-Jwt-Assertion')
    const path = url.pathname
    const localLogin = env.LOCAL_ADMIN === true
    if (!localLogin && !assertion) return reply('Admin sign-in required.', 403)
    const login = localLogin && (path === '/sign-in' || path === '/sign-out')
    const outlet = path === '/api/v1/wifi-outlets'
    const grows = path === '/api/v1/grows'
    const cameraMove = path === '/api/v1/camera/move'
    if (!(login || outlet || grows || cameraMove || path === '/api/v1/telemetry' || path === '/' ||
        path === '/sprout.svg' || path.startsWith('/assets/'))) return reply('Not found.', 404)
    if (request.method === 'POST') {
      if ((!outlet && !login && !cameraMove && !grows) || request.headers.get('Origin') !== url.origin ||
          (grows && request.headers.get('X-Farm-Local') !== 'grow-tracker') ||
          (cameraMove && request.headers.get('X-Farm-Camera') !== 'move') ||
          (outlet && request.headers.get('X-Farm-Local') !== 'outlet-test')) return reply('Control request rejected.', 403)
    } else if (request.method !== 'GET' && request.method !== 'HEAD') {
      return reply('Method unavailable.', 405)
    }
    // The binding pins the connection to the loopback gateway through the
    // encrypted tunnel. The URL supplies the Host header at the gateway.
    const originRequest = new Request('http://' + url.host + url.pathname + url.search, {
      method: request.method,
      headers: request.headers,
      body: request.body,
      duplex: 'half',
      redirect: 'manual',
    })
    const session = localLogin ? request.headers.get('Cookie')?.split(';')
      .map(value => value.trim()).find(value => /^__Host-farm-admin=[A-Za-z0-9_-]{43}$/.test(value)) : null
    if (session) originRequest.headers.set('Cookie', session)
    else originRequest.headers.delete('Cookie')
    if (localLogin) originRequest.headers.delete('Cf-Access-Jwt-Assertion')
    originRequest.headers.delete('Authorization')
    try {
      return await env.FARM_OPERATOR.fetch(originRequest)
    } catch {
      return reply('The farm controller could not be reached.', 503)
    }
  },
}
