'use strict'
const assert = require('node:assert/strict')
const dns = require('node:dns/promises')
const dgram = require('node:dgram')
const http = require('node:http')
const os = require('node:os')
const { once } = require('node:events')

async function lookup (iface, name, expected) {
  process.env.DNS_INTERFACE = iface
  const { address } = await dns.lookup(name + '.example', { family: 4 })
  assert.equal(address, expected)
  console.log(iface, name, address)
}

async function main () {
  assert.equal(process.getuid(), 1001)
  const { eth0, eth1 } = os.networkInterfaces()
  assert.ok(eth0.some(a => a.address === '10.0.2.15'))
  const local = '10.42.7.15'
  assert.ok(eth1.some(a => a.cidr === local + '/24' && a.mac === '52:54:00:12:34:57'))
  console.log('IPv4 ready')
  await lookup('eth0', 'first', '10.0.2.42')
  await lookup('eth1', 'second', '10.42.7.53')
  const req = http.get({ host: '10.42.7.53', port: 8080, path: '/routed', agent: false })
  const [res] = await once(req, 'response')
  assert.equal(res.socket.localAddress, local)
  let result = ''
  for await (const chunk of res) result += chunk
  assert.equal(result, 'outside')
  const socket = dgram.createSocket('udp4')
  socket.bind(28082, local)
  await once(socket, 'listening')
  assert.equal(socket.address().address, local)
  socket.setMulticastInterface(local)
  socket.setMulticastTTL(6)
  socket.setMulticastLoopback(false)
  socket.addMembership('232.1.2.3', local)
  const incoming = once(socket, 'message')
  await new Promise((resolve, reject) => socket.send('out', 28081, '232.1.2.3', err => err ? reject(err) : resolve()))
  console.log('joined eth1')
  const [body, peer] = await incoming
  assert.equal(body.toString(), 'in')
  assert.equal(peer.address, '10.42.7.53')
  socket.setBroadcast(true)
  await new Promise((resolve, reject) => {
    socket.send('broadcast', 28081, '255.255.255.255', err => err ? reject(err) : resolve())
  })
  socket.setBroadcast(false)
  socket.dropMembership('232.1.2.3', local)
  socket.close()
  await lookup('eth1', 'scoped', '10.42.7.99')
  console.log('dynamic passed')
}
main().catch(err => { console.error(err); process.exit(1) })
