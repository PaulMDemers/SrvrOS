'use strict'
const assert = require('node:assert/strict')
const cluster = require('node:cluster')
const http = require('node:http')
const { once } = require('node:events')

assert.equal(process.getuid(), 1001)
assert.equal(process.getgid(), 1001)

async function primary () {
  cluster.schedulingPolicy = cluster.SCHED_RR
  const workers = [cluster.fork(), cluster.fork()]
  const exits = workers.map(w => once(w, 'exit'))
  const ports = await Promise.all(workers.map(async w => (await once(w, 'listening'))[0].port))
  assert.ok(ports[0] >= 1024)
  assert.equal(ports[0], ports[1])
  const seen = new Set()
  for (let i = 0; i < 6; i++) {
    const res = await new Promise((resolve, reject) => {
      http.get({ host: '127.0.0.1', port: ports[0], agent: false }, resolve).on('error', reject)
    })
    let body = ''
    for await (const data of res) body += data
    const result = JSON.parse(body)
    assert.equal(result.uid, 1001)
    assert.equal(result.gid, 1001)
    seen.add(result.pid)
  }
  assert.deepEqual(seen, new Set(workers.map(w => w.process.pid)))
  cluster.disconnect()
  for (const exit of exits) assert.deepEqual(await exit, [0, null])
  console.log('non-root shared HTTP listener and worker shutdown passed')
}

if (cluster.isPrimary) {
  primary().catch(err => { console.error(err); process.exit(1) })
} else {
  http.createServer((req, res) => {
    res.end(JSON.stringify({ pid: process.pid, uid: process.getuid(), gid: process.getgid() }))
  }).listen(0, '127.0.0.1')
}
