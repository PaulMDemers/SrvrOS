'use strict'
const assert = require('node:assert/strict')
const fs = require('node:fs')
const { spawn, spawnSync } = require('node:child_process')
const cluster = require('node:cluster')
const http = require('node:http')
const { once } = require('node:events')

assert.equal(process.getuid(), 1001)
assert.equal(process.getgid(), 1001)

async function childActions () {
  const home = process.cwd()
  fs.mkdirSync('job', { mode: 0o700 })
  const expected = [home + '/job', 1001, 1001, 'ok']
  const script = 'console.log(JSON.stringify([process.cwd(),process.getuid(),process.getgid(),process.env.JOB]))'
  const child = spawn(process.execPath, ['-e', script], {
    cwd: 'job', env: { JOB: 'ok' }, stdio: ['ignore', 'pipe', 'ignore']
  })
  let output = ''
  child.stdout.on('data', buf => { output += buf })
  assert.deepEqual(await once(child, 'close'), [0, null])
  assert.deepEqual(JSON.parse(output), expected)
  const result = spawnSync(process.execPath, ['-e', "require('fs').writeFileSync('result', 'ok')"],
    { cwd: expected[0], stdio: 'ignore' })
  assert.ifError(result.error)
  assert.equal(result.status, 0)
  assert.equal(process.cwd(), home)
  assert.equal(fs.statSync('job/result').uid, 1001)
  fs.unlinkSync('job/result')
  fs.chmodSync('job', 0o600)
  const denied = spawnSync(process.execPath, ['-v'], { cwd: 'job', stdio: 'ignore' })
  assert.equal(denied.error?.code, 'EACCES')
  fs.chmodSync('job', 0o700)
  fs.rmdirSync('job')
  console.log('non-root spawn, cwd, ignored stdio, ownership and access checks passed')
}

async function primary () {
  await childActions()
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
