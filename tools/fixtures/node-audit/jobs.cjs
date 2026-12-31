'use strict'
const assert = require('node:assert/strict')
const { spawnSync } = require('node:child_process')
const probe = '/fat/bin/job-probe'
assert.equal(process.getuid(), 1001)
function run (program, args, options, expected = 0) {
  const child = spawnSync(program, args, { encoding: 'utf8', ...options })
  assert.ifError(child.error)
  assert.equal(child.status, expected, child.stdout + child.stderr)
  return child.stdout
}
const session = detached => run(probe, ['session'], {
  detached, uid: process.getuid(), gid: process.getgid()
}).trim().split(' ').map(Number)
const [pid, group, sid] = session(true)
assert.ok(pid > 1)
assert.equal(group, pid)
assert.equal(sid, pid)
const [ordinary, pgid, inherited] = session(false)
assert.notEqual(ordinary, pgid)
assert.notEqual(ordinary, inherited)
assert.equal(spawnSync(probe, ['session'], { uid: 0 }).error.code, 'EPERM')
assert.match(run(probe, ['stress']), /pipe reuse, group stop, continue and wait passed/)
const shell = (cmd, expected) => run('/fat/bin/sh', ['-c', cmd], {}, expected)
const resumed = shell('job-probe worker & kill -STOP %1; jobs -l; bg %1; fg %1', 17)
assert.match(resumed, /stopped group/)
assert.match(resumed, /worker resumed/)
const pipeline = shell('job-probe worker | cat & kill -STOP %1; bg %1; wait %1', 0)
assert.match(pipeline, /worker resumed/)
const terminated = shell('job-probe worker & kill -TERM %1; wait %1', 143)
assert.match(terminated, /status 143/)
console.log('AUDIT ' + JSON.stringify({ pid, group, sid, inherited, pipes: 110, rounds: 3, jobs: 3 }))
