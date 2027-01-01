'use strict'
// First observable user code. Host wall time includes loading and serial I/O.
console.log('AUDIT ready')
const initial = process.memoryUsage()
const assert = require('node:assert/strict')
const os = require('node:os')
const fs = require('node:fs')
const http = require('node:http')
const { once } = require('node:events')
const { Worker } = require('node:worker_threads')
const { spawnSync } = require('node:child_process')
const { createHash } = require('node:crypto')
const { performance } = require('node:perf_hooks')
const probe = {}
const metrics = { rss_bytes: initial.rss, heap_used_bytes: initial.heapUsed }

function check (name, fn) {
  try { probe[name] = fn() } catch (err) { probe[name] = err.code || err.message }
}

async function measure (key, fn) {
  const start = performance.now()
  await fn()
  metrics[key] = +(performance.now() - start).toFixed(3)
}

async function main () {
  assert.equal(process.platform, 'srvros')
  check('cpus', () => os.cpus().length)
  check('parallelism', () => os.availableParallelism())
  check('load', () => os.loadavg())
  check('interfaces', () => Object.values(os.networkInterfaces()).flat().map(i => i.family))
  check('user', () => os.userInfo().uid)
  check('priority', () => os.getPriority())
  check('statfs', () => fs.statfsSync('/vol').bsize)
  check('detached', () => {
    const child = spawnSync(process.execPath, ['--version'], { detached: true })
    return child.error?.code ?? child.status
  })
  check('sqlite', () => typeof require('node:sqlite').DatabaseSync)
  check('wasm', () => WebAssembly.validate(Uint8Array.of(0, 97, 115, 109, 1, 0, 0, 0)))
  check('icu', () => Intl.DateTimeFormat.supportedLocalesOf(['en', 'ja', 'fr', 'ar']))
  check('typescript', () => process.features.typescript ?? null)
  check('sqliteExtensions', () => {
    const db = new (require('node:sqlite').DatabaseSync)(':memory:', { allowExtension: true })
    db.close()
    return true
  })
  check('spareDescriptors', () => {
    const files = []
    try {
      while (files.length < 256) files.push(fs.openSync(__filename, 'r'))
      return { count: files.length, limit: 'probe cap' }
    } catch (err) {
      return { count: files.length, limit: err.code }
    } finally {
      for (const fd of files) fs.closeSync(fd)
    }
  })
  const v6 = require('node:net').createServer()
  try {
    v6.listen(0, '::1')
    await once(v6, 'listening')
    probe.ipv6Loopback = true
  } catch (err) { probe.ipv6Loopback = err.code || err.message }
  finally { if (v6.listening) v6.close() }
  const orders = Array.from({ length: 1000 }, (_, id) => ({ id, qty: id % 8, name: 'item-' + id }))
  await measure('json_ms', () => {
    for (let i = 0; i < 100; i++) assert.equal(JSON.parse(JSON.stringify(orders))[999].id, 999)
  })
  await measure('immediates_ms', async () => {
    for (let i = 0; i < 500; i++) await new Promise(resolve => setImmediate(resolve))
  })
  const bytes = Buffer.alloc(4 * 1024 * 1024, 0x61)
  await measure('sha256_ms', () => {
    for (let i = 0; i < 4; i++) assert.equal(createHash('sha256').update(bytes).digest().length, 32)
  })
  const file = '/vol/bench.dat'
  await measure('write_sync_ms', () => fs.writeFileSync(file, bytes, { flush: true }))
  await measure('read_cached_ms', () => assert(bytes.equals(fs.readFileSync(file))))
  fs.unlinkSync(file)
  if (probe.sqlite === 'function') {
    const db = new (require('node:sqlite').DatabaseSync)(':memory:')
    db.exec('CREATE TABLE orders(id INTEGER PRIMARY KEY, qty INTEGER)')
    const insert = db.prepare('INSERT INTO orders VALUES(?, ?)')
    await measure('sqlite_ms', () => {
      db.exec('BEGIN')
      for (const order of orders) insert.run(order.id, order.qty)
      db.exec('COMMIT')
      assert.equal(db.prepare('SELECT SUM(qty) AS qty FROM orders').get().qty, 3500)
    })
    db.close()
  }
  await measure('worker_ms', async () => {
    const worker = new Worker('require("node:worker_threads").parentPort.postMessage(42)', { eval: true })
    const exit = once(worker, 'exit')
    const [answer] = await once(worker, 'message')
    assert.equal(answer, 42)
    assert.deepEqual(await exit, [0])
  })
  const server = http.createServer((req, res) => res.end('ok'))
  server.listen(0, '127.0.0.1')
  await once(server, 'listening')
  const agent = new http.Agent({ keepAlive: true, maxSockets: 1 })
  try {
    await measure('http_ms', async () => {
      for (let i = 0; i < 25; i++) {
        const req = http.get({ host: '127.0.0.1', port: server.address().port, agent })
        const [res] = await once(req, 'response')
        assert.equal(res.statusCode, 200)
        let data = ''
        for await (const chunk of res) data += chunk
        assert.equal(data, 'ok')
      }
    })
  } finally {
    agent.destroy()
    server.close()
  }
  console.log('AUDIT ' + JSON.stringify({ platform: process.platform, arch: process.arch,
    node: process.version, v8: process.versions.v8, uv: process.versions.uv, probe, metrics }))
}
main().catch(err => { console.error(err); process.exitCode = 1 })
