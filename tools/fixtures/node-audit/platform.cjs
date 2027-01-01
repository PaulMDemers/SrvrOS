'use strict'

// Exercise both sides of each API contract in the same process.
const assert = require('node:assert/strict')
const fs = require('node:fs/promises')
const net = require('node:net')
const dgram = require('node:dgram')
const { once } = require('node:events')

async function main () {
  const dir = await fs.mkdtemp('/vol/platform-')
  const link = dir + '/link'
  const file = dir + '/target'
  try {
    await fs.symlink('target', link)
    await fs.lutimes(link, 123455, 123456)
    assert.equal((await fs.lstat(link)).mtimeMs, 123456000)
    await fs.writeFile(file, 'hello')
    await fs.utimes(link, 234566, 234567)
    await fs.lutimes(link, 345677, 345678)
    assert.equal((await fs.stat(file)).mtimeMs, 234567000)
    assert.equal((await fs.lstat(link)).mtimeMs, 345678000)
    assert.equal(await fs.readlink(link), 'target')
    assert.equal(await fs.readFile(link, 'utf8'), 'hello')
  } finally {
    await fs.rm(dir, { recursive: true, force: true })
  }

  const udp = dgram.createSocket('udp4')
  udp.bind(0)
  await once(udp, 'listening')
  const bound = udp.address()
  udp.close()
  assert.equal(bound.address, '0.0.0.0')
  assert(bound.port > 0)

  const tcp = net.createServer()
  const other = net.createServer()
  tcp.listen(0, '0.0.0.0')
  await once(tcp, 'listening')
  try {
    const { address, port } = tcp.address()
    assert.equal(address, '0.0.0.0')
    other.listen(port, address)
    await assert.rejects(once(other, 'listening'), { code: 'EADDRINUSE' })
    await new Promise(resolve => tcp.close(resolve))
    other.listen(port, address)
    await once(other, 'listening')
    assert.equal(other.address().port, port)
  } finally {
    if (tcp.listening) tcp.close()
    if (other.listening) other.close()
  }
  console.log('AUDIT ' + JSON.stringify({ linkTimes: true, udp: bound, tcpRebind: true }))
}
main().catch(err => { console.error(err); process.exitCode = 1 })
