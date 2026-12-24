// Exercise the same tree and hit testing used by the guest with a small host fixture.
import assert from 'node:assert/strict'
import { mkdirSync, mkdtempSync, rmSync, symlinkSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { test } from 'node:test'
import { decoder, scripts, geometry } from '../userspace/code/tools.mjs'
import { Project, search } from '../userspace/code/project.mjs'
import { hit, view } from '../userspace/code/view.mjs'

test('browse nested roots lazily without following links or scanning packages', t => {
  const root = mkdtempSync(join(tmpdir(), 'srvr-code-'))
  t.after(() => rmSync(root, { recursive: true }))
  for (const dir of ['src', 'node_modules', 'dist', '.git']) mkdirSync(join(root, dir))
  symlinkSync(root, join(root, 'loop'))
  const tree = new Project([root, '/unopened'])
  tree.navigate(79)
  assert.deepEqual(tree.entries.map(d => d.path), [root, join(root, 'src'), '/unopened'])
  const file = join(root, 'src', 'main.ts')
  writeFileSync(file, 'export {}')
  tree.navigate(81)
  tree.navigate(40)
  tree.navigate(81)
  assert.equal(tree.navigate(40), file)
  tree.navigate(80)
  assert.equal(tree.current.name, 'src')
  tree.navigate(80)
  tree.navigate(80)
  tree.navigate(80)
  assert.equal(tree.entries.length, 2)
  assert.equal(tree.current.path, root)
})

test('keep active tab visible across resizes and distinguish close from select', () => {
  const docs = Array.from({ length: 10 }, (_, n) => ({
    name: 'src/' + n + '.ts', base: n + '.ts', text: '', left: 0, top: 0,
    position: () => ({ line: 0, character: 0 }), issues: []
  }))
  const ui = { docs, active: docs.at(-1), status: '', search: null, project: new Project(['/src']) }
  for (const [width, height] of [[1180, 611], [850, 400], [650, 400], [280, 240]]) {
    Object.assign(ui, { width, height })
    const frame = view(ui)
    assert.ok(frame.endsWith('\nP\n'))
    assert.doesNotMatch(frame, /NaN|undefined/)
    if (width < 650) {
      assert.equal(hit(ui, 20, 95), undefined)
      continue
    }
    const tab = frame.split('\n').find(s => s.endsWith(' 9.ts'))
    const x = Number(tab.split(' ')[2])
    assert.deepEqual(hit(ui, x, 64), { tab: ui.active, close: false })
    const close = frame.split('\n').findLast(s => s.endsWith(' x'))
    assert.deepEqual(hit(ui, Number(close.split(' ')[2]), 64), { tab: ui.active, close: true })
    if (width >= 850) assert.deepEqual(hit(ui, 20, 95), { entry: 0 })
  }
})

test('search multiple projects including unsaved files and skip generated and binary content', async t => {
  const root = mkdtempSync(join(tmpdir(), 'srvr-search-'))
  t.after(() => rmSync(root, { recursive: true }))
  const roots = ['typed', 'react-app'].map(name => join(root, name))
  for (const path of roots) {
    mkdirSync(path)
    for (const dir of ['dist', 'node_modules', '.git']) {
      mkdirSync(join(path, dir))
      writeFileSync(join(path, dir, 'test'), 'needle')
    }
    symlinkSync(root, join(path, 'loop'))
    writeFileSync(join(path, 'bytes'), 'needle\0')
  }
  const file = join(roots[0], 'index.ts')
  writeFileSync(file, 'old text')
  writeFileSync(join(roots[1], 'App.tsx'), 'needle')
  const docs = [{ path: file, text: 'first\r\n😀needle and needle' }]
  const result = await search(roots, docs, 'needle', () => false)
  assert.equal(result.skipped, 2)
  assert.deepEqual(result.matches.map(m => [m.line, m.column, m.at]), [[2, 3, 9], [2, 14, 20], [1, 1, 0]])
  assert.equal((await search(roots, docs, 'old text', () => false)).matches.length, 0)
  assert.equal((await search(roots, docs, 'needle', () => true)).matches.length, 0)
  assert.equal((await search(roots, docs, 'needle', () => false, 1)).capped, true)
})

test('npm picker reads the selected project and keeps script names as data', t => {
  const root = mkdtempSync(join(tmpdir(), 'srvr-scripts-'))
  t.after(() => rmSync(root, { recursive: true }))
  writeFileSync(join(root, 'package.json'), JSON.stringify({ scripts: { 'test:types': 'tsc', 'name with spaces': 'echo ok', invalid: 1 } }))
  assert.deepEqual(scripts(root), [{ name: 'test:types', command: 'tsc' }, { name: 'name with spaces', command: 'echo ok' }])
})

test('terminal snapshots survive partial reads and multiple frames per chunk', () => {
  const frames = []
  const feed = decoder(frame => frames.push(frame))
  const bytes = Buffer.from(new Uint32Array([2, 1, 1, 0, 0, 0x3bb, 32]).buffer)
  feed(bytes.subarray(0, 7))
  feed(bytes.subarray(7, 22))
  assert.equal(frames.length, 0)
  feed(Buffer.concat([bytes.subarray(22), bytes]))
  assert.equal(frames.length, 2)
  assert.deepEqual(frames[0].lines, ['λ'])
  assert.throws(() => feed(Buffer.alloc(20)), /dimensions/)
  assert.equal(geometry(1180, 611).columns, 114)
})

test('archive frames allow bounded history while ordinary frames reject oversized screens', () => {
  const frames = []
  const feed = decoder(frame => frames.push(frame))
  const history = Buffer.alloc((5 + 576) * 4)
  history.writeUInt32LE(1)
  history.writeUInt32LE(576, 4)
  history.writeUInt32LE(0xffffffff, 12)
  feed(history)
  assert.equal(frames[0].lines.length, 576)
  history.writeUInt32LE(0, 12)
  assert.throws(() => feed(history), /dimensions/)
})

test('clicking a scrolled list selects the visible result without moving the editor cursor', () => {
  const ui = { width: 1180, height: 611, project: new Project(['/src']),
    active: {}, docs: [], panel: { items: Array(20).fill({}), index: 16 } }
  const { top, rows } = geometry(ui.width, ui.height)
  assert.deepEqual(hit(ui, 24, top + 43), { panel: true, index: 17 - rows })
  assert.deepEqual(hit(ui, ui.width - 26, top + 7), { panel: true, close: true })
})
