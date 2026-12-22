import test from 'node:test'
import assert from 'node:assert/strict'
import worker from './admin-worker.mjs'

test('grow journal updates require the operator origin and tracker header', async () => {
  const host = 'admin.example.com'
  const env = { ADMIN_HOST: host, FARM_OPERATOR: { fetch: () => new Response(null, {status: 204}) } }
  const write = (origin, header) => worker.fetch(new Request('https://' + host + '/api/v1/grows', {
    method:'POST', headers: {Origin:origin, 'Cf-Access-Jwt-Assertion':'fixture', 'X-Farm-Local':header},
  }), env)
  assert.equal((await write('https://other.example','grow-tracker')).status,403)
  assert.equal((await write('https://' + host,'outlet-test')).status,403)
  assert.equal((await write('https://' + host,'grow-tracker')).status,204)
})

test('the admin Worker forwards only owner-session requests to the private gateway', async () => {
  const host = 'admin.example.com'
  let forwarded = 0
  const env = {
    ADMIN_HOST: host,
    FARM_OPERATOR: { async fetch(request) {
      forwarded++
      assert.equal(request.url, 'http://' + host + '/api/v1/wifi-outlets')
      assert.equal(request.headers.get('Cf-Access-Jwt-Assertion'), 'fixture-only')
      assert.equal(request.headers.get('Cookie'), null)
      return new Response(null, { status: 204 })
    } },
  }
  const run = (path, method, origin, token) => worker.fetch(new Request('https://' + host + path, {
    method, headers: {
      Origin: origin,
      Cookie: 'CF_Authorization=fixture',
      'X-Farm-Local': 'outlet-test',
      ...(token ? { 'Cf-Access-Jwt-Assertion': token } : {}),
    },
  }), env)
  assert.equal((await run('/api/v1/wifi-outlets', 'GET', '', '')).status, 403)
  assert.equal((await run('/api/camera', 'GET', '', 'fixture-only')).status, 404)
  assert.equal((await run('/api/v1/wifi-outlets', 'POST', 'https://other.example', 'fixture-only')).status, 403)
  assert.equal((await run('/api/v1/wifi-outlets', 'POST', 'https://' + host, 'fixture-only')).status, 204)
  assert.equal(forwarded, 1)
})
