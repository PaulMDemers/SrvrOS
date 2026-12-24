// Exercise the same tree and hit testing used by the guest with a small host fixture.
import assert from 'node:assert/strict'
import { mkdirSync, mkdtempSync, rmSync, symlinkSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { test } from 'node:test'
import { Project } from '../userspace/code/project.mjs'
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
