'use strict'
const assert = require('node:assert/strict')
const dns = require('node:dns/promises')
const os = require('node:os')
const dgram = require('node:dgram')
const { once } = require('node:events')

async function send (address, type, data) {
  const socket = dgram.createSocket(type)
  const reply = once(socket, 'message')
  socket.send(data, 28080, address)
  const [message, peer] = await reply
  assert.equal(message.toString(), data + ' ok')
  assert.equal(peer.address, address)
  socket.close()
  console.log(data, address)
}

async function main () {
  assert.equal(process.getuid(), 1001)
  const { eth0, eth1 } = os.networkInterfaces()
  if (process.argv[2] === 'delegate') {
    assert.ok(eth1.some(a => a.cidr === '2001:db8:3200::1/64'))
    assert.ok(!eth0.some(a => a.address.startsWith('2001:db8:3200:')))
    console.log('delegated router ready')
    await send('2001:db8:3200:7::80', 'udp6', 'subnet7')
    await send('2001:db8:3200:ff::80', 'udp6', 'subnet255')
    console.log('delegated router address passed')
    return
  }
  if (process.argv[2] === 'sparse') {
    assert.ok(eth0.some(a => a.address === '2001:db8:1::15'))
    assert.ok(eth1.some(a => a.address === '2001:db8:2::15'))
    console.log('DHCPv6 ready')
    process.env.DNS_INTERFACE = 'eth1'
    const { address } = await dns.lookup('leased.example', { family: 4 })
    assert.equal(address, '198.51.100.44')
    console.log('DHCPv6 DNS passed')
    await send(address, 'udp4', 'runtime4')
    await send('2001:db8:7::44', 'udp6', 'runtime6')
    console.log('runtime routes passed')
    return
  }
  assert.ok(eth0.some(a => a.cidr === '10.0.2.15/24'))
  assert.ok(eth1.some(a => a.cidr === '10.42.7.15/23'))
  console.log('leases ready')
  process.env.DNS_INTERFACE = 'eth1'
  const { address } = await dns.lookup('routed.example', { family: 4 })
  assert.equal(address, '198.51.100.44')
  await send(address, 'udp4', 'longest')
  await send('198.51.101.44', 'udp4', 'metric')
  await send('2001:db8:7::44', 'udp6', 'IPv6 route')
  console.log('routing passed')
}
main().catch(err => { console.error(err); process.exit(1) })
