'use strict'
const assert = require('node:assert/strict')
const http = require('node:http')
const dgram = require('node:dgram')
const { once } = require('node:events')
const os = require('node:os')

async function main () {
  assert.equal(process.getuid(), 1001)
  const { eth0, eth1 } = os.networkInterfaces()
  assert.ok(eth0.some(a => a.address === '2001:db8:1:0:5054:ff:fe12:3456'))
  assert.ok(eth1.some(a => a.address === '2001:db8:2:0:5054:ff:fe12:3457'))
  assert.ok(eth1.some(a => a.scopeid === 3 && a.mac === '52:54:00:12:34:57'))
  const socket = dgram.createSocket('udp6')
  socket.bind(28080, '::')
  await once(socket, 'listening')
  const group = 'ff3e::8000:1234'
  const source = '2001:db8:2::99'
  socket.addSourceSpecificMembership(source, group, '::%eth1')
  socket.setMulticastInterface('::%eth1')
  socket.setMulticastTTL(7)
  socket.setMulticastLoopback(false)
  const message = once(socket, 'message')
  socket.send('secondary', 28081, group)
  console.log('secondary ready')
  const [body, peer] = await message
  assert.equal(peer.address, source)
  assert.equal(body.toString(), 'routed')
  socket.dropSourceSpecificMembership(source, group, '::%eth1')
  socket.close()
  const req = http.get({ host: source, port: 8080, path: '/routed', agent: false })
  const [res] = await once(req, 'response')
  let result = ''
  for await (const chunk of res) result += chunk
  assert.equal(result, 'outside')
  console.log('interfaces passed')
}
main().catch(err => { console.error(err); process.exit(1) })
