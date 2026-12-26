import assert from 'node:assert/strict'
import { execFileSync } from 'node:child_process'
import { mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { test } from 'node:test'
import { Git, parseStatus, repository } from '../userspace/code/git.mjs'
import { compare, mergedText } from '../userspace/code/merge.mjs'

function fixture (t) {
  const root = mkdtempSync(join(tmpdir(), 'silver-git-'))
  t.after(() => rmSync(root, { recursive: true, force: true }))
  const run = (...args) => execFileSync('git', args, { cwd: root, stdio: ['ignore', 'pipe', 'pipe'],
    env: { PATH: process.env.PATH, GIT_CONFIG_NOSYSTEM: '1', GIT_CONFIG_GLOBAL: '/dev/null' } }).toString().trim()
  run('init', '-b', 'main', '--template=')
  run('config', 'user.name', 'Test')
  run('config', 'user.email', 'test@example.invalid')
  mkdirSync(join(root, 'pkg'))
  const write = (name, text) => writeFileSync(join(root, name), text)
  return { root, run, write, git: new Git(root, 'git') }
}

test('Git status parses spaces, untracked, staged, modified and unmerged paths', () => {
  const state = parseStatus('## main\0?? a b\0MM m\0UU path\0AA both\0')
  assert.equal(state.branch, 'main')
  assert.deepEqual(state.items.map(i => [i.path, i.staged, i.conflict]), [
    ['a b', false, false], ['m', true, false], ['path', false, true], ['both', false, true]
  ])
  assert.throws(() => parseStatus('## main\0 M ../file\0'))
})

test('stage literal paths, unstage on unborn branch and reject changes since review', async t => {
  const { root, run, write, git } = fixture(t)
  const name = 'pkg/-file [1].ts'
  assert.equal(repository(join(root, name), root), root)
  write(name, 'const value = 1')
  await git.stage((await git.status()).items[0])
  await git.unstage((await git.status()).items[0])
  assert.equal(run('ls-files'), '')
  await git.stage((await git.status()).items[0])
  const snapshot = await git.snapshot()
  write('pkg/extra.js', 'extra')
  run('add', 'pkg/extra.js')
  await assert.rejects(git.commit('stale', snapshot), /Index changed/)
  run('rm', '--cached', 'pkg/extra.js')
  await git.commit('first', await git.snapshot())
  write(name, 'second')
  const item = (await git.status()).items.find(i => i.path === name)
  await git.stage(item)
  await git.unstage({ ...item, staged: true, code: 'M ' })
  assert.equal(readFileSync(join(root, name), 'utf8'), 'second')
  assert.equal(run('show', ':' + name), 'const value = 1')
})

test('merge from three Git stages, block markers and commit only staged files', async t => {
  const { root, run, write, git } = fixture(t)
  const name = 'pkg/price.ts'
  write(name, 'base\n')
  run('add', '.')
  run('commit', '-m', 'base')
  run('checkout', '-b', 'topic')
  write(name, 'theirs\n')
  run('commit', '-am', 'topic')
  run('checkout', 'main')
  write(name, 'ours\n')
  run('commit', '-am', 'main')
  assert.throws(() => run('merge', 'topic'))
  const state = await git.status()
  assert(state.merge)
  const item = state.items[0]
  assert(item.conflict)
  await assert.rejects(git.stage(item), /markers/)
  const { base, ours, theirs } = await git.stages(item)
  assert.deepEqual([base, ours, theirs], ['base\n', 'ours\n', 'theirs\n'])
  const plan = compare(base, ours, theirs)
  plan.conflicts[0].choice = 'disk'
  write(name, mergedText(plan))
  write('extra.js', 'keep out')
  await git.stage(item)
  await git.commit('resolved', await git.snapshot())
  assert.equal(run('show', 'HEAD:' + name), 'theirs')
  assert.equal(run('show', '-s', '--format=%P', 'HEAD').split(' ').length, 2)
  assert.equal(run('status', '--porcelain'), '?? extra.js')
  assert.equal(repository(join(root, name), join(root, 'pkg')), undefined)
  run('fsck', '--full')
})

test('branch create, switch, fast-forward and safe delete', async t => {
  const { git, run, write } = fixture(t)
  write('a', 'one')
  run('add', '.')
  run('commit', '-m', 'initial')
  await git.branch('create', 'fix/a')
  write('a', 'two')
  run('commit', '-am', 'fix')
  await git.branch('switch', 'main')
  await assert.rejects(git.branch('delete', 'fix/a'))
  await git.branch('merge', 'fix/a')
  await git.branch('delete', 'fix/a')
  assert.deepEqual(await git.branches(), { current: 'main', names: ['main'] })
  assert.equal(run('show', 'HEAD:a'), 'two')
  await assert.rejects(git.branch('create', '--help'))
  run('config', 'remote.origin.url', 'https://example.invalid/test.git')
  const target = await git.destination()
  run('config', 'remote.origin.url', 'https://example.invalid/changed.git')
  await assert.rejects(git.remote('push', target), /changed/)
})

test('stage and reverse individual hunks with preceding inserts, deletes, spaces and no final newline', async t => {
  const { root, git, run, write } = fixture(t)
  const name = 'pkg/a b.ts'
  const base = 'a\nb\nc\nd\ne'
  const edited = 'extra\na\nc\nd\nlast'
  write(name, base)
  run('add', '.')
  run('commit', '-m', 'base')
  write(name, edited)
  const item = (await git.status()).items[0]
  const plan = await git.hunks(item, false)
  assert.equal(plan.hunks.length, 3)
  await git.applyHunk(plan, 2)
  assert.equal(run('show', ':' + name), 'a\nb\nc\nd\nlast')
  await assert.rejects(git.applyHunk(plan, 0), /changed/)
  await git.applyHunk(await git.hunks(item, false), 1)
  assert.equal(run('show', ':' + name), 'a\nc\nd\nlast')
  await git.applyHunk(await git.hunks(item, false), 0)
  assert.equal(run('show', ':' + name), edited)
  await git.applyHunk(await git.hunks((await git.status()).items[0], true), 1)
  assert.equal(run('show', ':' + name), 'extra\na\nb\nc\nd\nlast')
  assert.equal(readFileSync(join(root, name), 'utf8'), edited)
})

test('conflicted merge, stale abort and preserving unrelated unstaged edits', async t => {
  const { git, root, run, write } = fixture(t)
  write('a', 'base\n')
  write('b', 'unrelated\n')
  run('add', '.')
  run('commit', '-m', 'base')
  run('checkout', '-b', 'feature')
  write('a', 'theirs\n')
  run('commit', '-am', 'theirs')
  run('checkout', 'main')
  write('a', 'ours\n')
  run('commit', '-am', 'ours')
  write('b', 'keep this\n')
  run('add', 'b')
  await assert.rejects(git.mergePreview('feature'), /unstage/)
  run('reset', 'HEAD', '--', 'b')
  const plan = await git.mergePreview('feature')
  assert.equal(await git.applyMerge(plan), 'conflicted')
  const abort = await git.mergePreview(null)
  write('a', 'resolved\n')
  run('add', 'a')
  await assert.rejects(git.applyMerge(abort), /changed/)
  assert.equal(await git.applyMerge(await git.mergePreview(null)), 'aborted')
  assert.equal(readFileSync(join(root, 'a'), 'utf8'), 'ours\n')
  assert.equal(readFileSync(join(root, 'b'), 'utf8'), 'keep this\n')
  assert.equal((await git.status()).merge, false)
})

test('review clean divergent merge before committing and refuse a moved branch', async t => {
  const { git, run, write } = fixture(t)
  write('a', 'base')
  run('add', '.')
  run('commit', '-m', 'base')
  run('checkout', '-b', 'feature')
  write('b', 'feature')
  run('add', 'b')
  run('commit', '-m', 'feature')
  run('checkout', 'main')
  write('a', 'main')
  run('commit', '-am', 'main')
  const plan = await git.mergePreview('feature')
  run('branch', '-f', 'feature', 'HEAD^')
  await assert.rejects(git.applyMerge(plan), /changed/)
  run('branch', '-f', 'feature', plan.tip)
  assert.equal(await git.applyMerge(plan), 'ready to commit')
  assert.equal(run('rev-parse', 'HEAD'), plan.head)
  assert.equal(run('show', ':b'), 'feature')
  await git.commit('reviewed', await git.snapshot())
  assert.equal(run('show', '-s', '--format=%P'), plan.head + ' ' + plan.tip)
  assert.equal(await git.applyMerge(await git.mergePreview('feature')), 'already up to date')
})
