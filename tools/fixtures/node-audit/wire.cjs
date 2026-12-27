'use strict'
const assert = require('node:assert/strict')
const http = require('node:http')
const dgram = require('node:dgram')
const dns = require('node:dns/promises')
const { once } = require('node:events')
async function main () {
  assert.equal((await dns.lookup('localhost', { family: 6 })).address, '::1')
  const server = http.createServer((req, res) => res.end(req.socket.remoteAddress))
  server.listen(0, '::1')
  await once(server, 'listening')
  const req = http.get({ host: '::1', port: server.address().port, agent: false })
  const [res] = await once(req, 'response')
  let address = ''
  for await (const chunk of res) address += chunk
  assert.equal(address, '::1')
  await new Promise(resolve => server.close(resolve))
  const udp = dgram.createSocket('udp6')
  udp.bind(28080, '::')
  await once(udp, 'listening')
  console.log('wire ready')
  const [msg, peer] = await once(udp, 'message')
  assert.equal(peer.family, 'IPv6')
  assert.equal(msg.toString(), 'wire request')
  await new Promise((resolve, reject) => {
    udp.send('wire reply', peer.port, peer.address, err => err ? reject(err) : resolve())
  })
  udp.close()
  console.log('wire passed')
}
main().catch(e => { console.error(e); process.exitCode = 1 })
