'use strict'
const net = require('node:net')
const { once } = require('node:events')
const { spawnSync } = require('node:child_process')
const assert = require('node:assert/strict')

async function main () {
  const child = spawnSync('cat', [], { input: 'hello world', encoding: 'utf8' })
  const cat = { status: child.status, error: child.error?.code, echoed: child.stdout === 'hello world' }
  const servers = []
  let error
  try {
    for (let i = 0; i < 8; i++) {
      const server = net.createServer()
      try {
        server.listen(0, '0.0.0.0')
        await once(server, 'listening')
        servers.push(server)
      } catch (err) {
        error = err.code
        break
      }
    }
    assert(servers.length > 0)
    assert.equal(new Set(servers.map(s => s.address().port)).size, servers.length)
  } finally {
    await Promise.all(servers.map(s => new Promise(resolve => s.close(resolve))))
  }
  const next = net.createServer()
  next.listen(0, '0.0.0.0')
  await once(next, 'listening')
  next.close()
  console.log('AUDIT ' + JSON.stringify({ cat, listeners: servers.length, error, relisten: true }))
}
main().catch(err => { console.error(err); process.exitCode = 1 })
