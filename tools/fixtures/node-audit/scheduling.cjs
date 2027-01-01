'use strict'

const assert = require('node:assert/strict')
const os = require('node:os')
const fs = require('node:fs')
const net = require('node:net')
const { spawn } = require('node:child_process')
const { once } = require('node:events')
const { setTimeout: sleep } = require('node:timers/promises')

async function waitFor (path) {
  const limit = Date.now() + 60000
  while (!fs.existsSync(path)) {
    assert(Date.now() < limit, path)
    await sleep(25)
  }
}

function burn (until) {
  const start = process.cpuUsage()
  let n = 1
  while (Date.now() < until) {
    for (let i = 0; i < 100000; i++) n = Math.imul(n, 31) + i
  }
  assert(Number.isFinite(n))
  return process.cpuUsage(start).user
}

async function child () {
  assert.equal(os.getPriority(), 7)
  fs.writeFileSync('/vol/ready', '')
  await waitFor('/vol/go')
  assert.equal(os.getPriority(), 19)
  const usec = burn(Number(fs.readFileSync('/vol/until', 'utf8')))
  fs.writeFileSync('/vol/result', String(usec))
}

async function main () {
  const cpus = os.cpus()
  assert.equal(cpus.length, os.availableParallelism())
  assert(cpus[0].model.trim().length && cpus[0].speed >= 0)
  const sample = { cpus }
  os.setPriority(7)
  const worker = spawn(process.execPath, [__filename, 'child'], { stdio: 'inherit' })
  const done = once(worker, 'exit')
  os.setPriority(-20)
  await waitFor('/vol/ready')
  assert.equal(os.getPriority(worker.pid), 7)
  os.setPriority(worker.pid, 19)
  const before = os.cpus()[0].times
  sample.initialLoad = os.loadavg()
  const until = Date.now() + 8000
  fs.writeFileSync('/vol/until', String(until))
  fs.writeFileSync('/vol/go', '')
  sample.highUserUs = burn(until)
  assert.equal((await done)[0], 0)
  sample.lowUserUs = Number(fs.readFileSync('/vol/result', 'utf8'))
  os.setPriority(0)
  sample.after = os.cpus()[0].times
  sample.load = os.loadavg()
  assert(sample.lowUserUs > 0 && sample.highUserUs > sample.lowUserUs)
  assert(sample.after.nice > before.nice && sample.after.user > before.user)
  assert(sample.load.every((value, i) => value > 0 && value !== sample.initialLoad[i]))

  const servers = []
  try {
    for (let i = 0; i < 32; i++) {
      const server = net.createServer(socket => socket.end(String(i)))
      server.listen(0, '127.0.0.1')
      await once(server, 'listening')
      servers.push(server)
    }
    const ports = servers.map(s => s.address().port)
    assert.equal(new Set(ports).size, servers.length)
    for (const [i, port] of ports.entries()) {
      const socket = net.connect(port, '127.0.0.1')
      let data = ''
      socket.on('data', chunk => { data += chunk })
      await once(socket, 'close')
      assert.equal(data, String(i))
    }
    sample.listeners = ports.length
  } finally {
    await Promise.all(servers.map(s => new Promise(resolve => s.close(resolve))))
  }
  console.log('AUDIT ' + JSON.stringify(sample))
}

;(process.argv[2] === 'child' ? child() : main()).catch(err => {
  console.error(err)
  process.exitCode = 1
})
