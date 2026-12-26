// Exercise the same tree and hit testing used by the guest with a small host fixture.
import assert from 'node:assert/strict'
import { existsSync, readFileSync, mkdirSync, mkdtempSync, rmSync, symlinkSync, writeFileSync } from 'node:fs'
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

test('debug source locations map generated columns to original TS lines', async () => {
  const { projectFile, sourceMapper } = await import('../userspace/code/debug.mjs')
  const origin = 'http://127.0.0.1:5173'
  const file = projectFile('/workspace', origin, origin + '/src/count.ts?t=123')
  assert.equal(file, '/workspace/src/count.ts')
  for (const url of [origin + '/node_modules/vite/index.js', origin + '/@fs/home/user/test.ts',
    origin + '/..%2foutside.ts', origin + '/src/global.css', 'https://other.test/count.ts']) {
    assert.equal(projectFile('/workspace', origin, url), undefined)
  }
  const map = { version: 3, sources: ['count.ts'], names: [], mappings: ';AAAA,IAEI' }
  const uri = 'data:application/json;charset=utf-8;base64,' + Buffer.from(JSON.stringify(map)).toString('base64')
  const lookup = sourceMapper(uri, file)
  assert.equal(lookup({ lineNumber: 0, columnNumber: 0 }), undefined)
  assert.deepEqual(lookup({ lineNumber: 1, columnNumber: 4 }), { line: 2, character: 4 })
  assert.equal(lookup({ lineNumber: 2, columnNumber: 0 }), undefined)
})

test('scope inspection excludes getters and functions and preserves falsy primitive values', async () => {
  const { variables } = await import('../userspace/code/debug.mjs')
  const values = variables([{ name: 'getter', get: {} }, { name: 'method', value: { type: 'function' } },
    { name: 'total', value: { type: 'number', value: 0 } },
    { name: 'valid', value: { type: 'boolean', value: false } },
    { name: 'items', value: { type: 'object', description: 'Array(2)', objectId: 'array' } },
    { name: 'empty', value: { type: 'object', subtype: 'null', value: null } },
    { name: 'wrapped', value: { type: 'object', subtype: 'proxy', description: 'Proxy', objectId: 'proxy' } },
    { name: 'symbol', writable: true, symbol: {}, value: { type: 'number', value: 5 } }])
  assert.deepEqual(values.map(v => v.value), ['0', 'false', 'Array(2)', 'null', 'Proxy', '5'])
  assert.equal(values[4].id, undefined)
  assert.equal(values[5].writable, false)
  assert.equal(values[2].id, 'array')
})

test('debugger binds only executable positions and removes the matching remote breakpoint', async () => {
  const { Debugger } = await import('../userspace/code/debug.mjs')
  const debug = new Debugger(() => {}, () => {})
  const file = '/src/index.ts'
  const script = { bindings: new Map(), sites: [{ lineNumber: 8, columnNumber: 4 }],
    queue: Promise.resolve(), map: () => ({ line: 5, character: 2 }) }
  const calls = []
  debug.call = async (method, params) => {
    calls.push({ method, params })
    return { breakpointId: 'remote' }
  }
  debug.scripts.set(file, script)
  debug.toggle(file, 4)
  debug.toggle(file, 5)
  await script.queue
  assert.equal(debug.bound(file, 4), false)
  assert.equal(debug.bound(file, 5), true)
  debug.toggle(file, 5)
  await script.queue
  assert.equal(debug.bound(file, 5), false)
  assert.deepEqual(calls, [
    { method: 'Debugger.setBreakpoint', params: { location: script.sites[0] } },
    { method: 'Debugger.removeBreakpoint', params: { breakpointId: 'remote' } }
  ])
})

test('debugger navigates mapped frames, expands nested objects and ignores late scope replies', async () => {
  const { Debugger } = await import('../userspace/code/debug.mjs')
  const visited = []
  const debug = new Debugger(() => {}, frame => visited.push(frame.name))
  debug.scripts.set('/src/index.ts', { scriptId: 'a', map: loc => ({ line: loc.lineNumber, character: 0 }) })
  const location = { scriptId: 'a', lineNumber: 3 }
  const scopeChain = [{ type: 'local', object: { objectId: 'locals' } }]
  debug.properties = async id => id === 'locals'
    ? [{ name: 'state', id: 'object' }] : [{ name: 'counter', value: '2', id: 'nested' }]
  await debug.message({ method: 'Debugger.paused', params: { callFrames: [
    { functionName: 'increment', location, scopeChain },
    { functionName: 'internal', location: { scriptId: 'other' } },
    { functionName: 'click', location, scopeChain }
  ] } })
  assert.equal(debug.pause.frames.length, 2)
  await debug.expand()
  const { vars } = debug.pause
  assert.equal(vars[1].name, 'counter')
  assert.equal(vars[1].parent, vars[0])
  assert.equal(vars[1].id, 'nested')
  debug.pause.selected = 1
  await debug.expand()
  assert.equal(vars[2].depth, 2)
  debug.pause.selected = 0
  await debug.expand()
  assert.equal(debug.pause.vars.length, 1)
  let finish
  debug.properties = () => new Promise(resolve => { finish = resolve })
  const switching = debug.frame(1)
  await debug.message({ method: 'Debugger.resumed' })
  finish([{ name: 'stale' }])
  await switching
  assert.equal(debug.pause, null)
  assert.deepEqual(visited, ['increment', 'click'])
})

test('debug panel hit testing tracks scrolled frames and variables', () => {
  const pause = { frames: Array(20).fill({}), index: 14, vars: Array(20).fill({}), selected: 16 }
  const ui = { width: 1180, height: 611, project: new Project(['/src']),
    active: {}, docs: [], panel: { kind: 'debug' }, debug: { pause } }
  const { top, rows } = geometry(ui.width, ui.height)
  assert.deepEqual(hit(ui, 24, top + 43), { frame: 15 - rows })
  assert.deepEqual(hit(ui, 640, top + 43), { variable: 17 - rows })
  assert.equal(hit(ui, 640, top + 4), undefined)
})

test('Node accepts the launched inspector loopback banner and maps only project scripts', async () => {
  const { inspectorEndpoint } = await import('../userspace/code/node-session.mjs')
  const { nodeFile } = await import('../userspace/code/debug.mjs')
  const endpoint = 'ws://127.0.0.1:41423/186fb058-9102-4964-953c-fcff026ff26a'
  assert.equal(inspectorEndpoint('Debugger listening on ' + endpoint), endpoint)
  assert.equal(inspectorEndpoint('Debugger listening on ws://localhost:41423/abc'), undefined)
  assert.equal(inspectorEndpoint('log Debugger listening on ' + endpoint), undefined)
  const project = '/vol/demo'
  assert.equal(nodeFile(project, 'file:///vol/demo/server.cjs'), '/vol/demo/server.cjs')
  assert.equal(nodeFile(project, 'node:fs'), undefined)
  assert.equal(nodeFile(project, 'file:///vol/demo/node_modules/pkg/index.js'), undefined)
  assert.equal(nodeFile(project, 'file:///vol/demo2/test.js'), undefined)
  const output = project + '/.srvr-code-123'
  const compiled = source => nodeFile(project, 'file://' + output + '/server.js',
    'data:application/json;base64,' + Buffer.from(JSON.stringify({ sources: [source] })).toString('base64'), output)
  assert.equal(compiled('../server.ts'), '/vol/demo/server.ts')
  assert.equal(compiled('../../server.ts'), undefined)
})

test('Node waits for exit notification and drops the inspector before child cleanup', async () => {
  const { Debugger } = await import('../userspace/code/debug.mjs')
  const debug = new Debugger(() => {}, () => {})
  const events = []
  debug.target = { disconnected: message => events.push(message) }
  debug.ws = { readyState: 1, send: text => events.push(JSON.parse(text).method), close: () => events.push('closed') }
  await debug.message({ method: 'NodeRuntime.waitingForDisconnect' })
  assert.deepEqual(events, ['NodeWorker.disable', 'Debugger.disable', 'closed', 'Node finished'])
  assert.equal(debug.target, undefined)
  assert.equal(debug.ws, null)
})

test('Node worker sessions separate overlapping request IDs and return to main on exit', async () => {
  const { Debugger } = await import('../userspace/code/debug.mjs')
  const debug = new Debugger(() => {}, () => {})
  const sent = []
  debug.target = {}
  debug.call = async (method, params) => {
    assert.equal(method, 'NodeWorker.sendMessageToWorker')
    const { id, method: command } = JSON.parse(params.message)
    sent.push([params.sessionId, id, command])
    await debug.message({ method: 'NodeWorker.receivedMessageFromWorker', params: {
      sessionId: params.sessionId, message: JSON.stringify({ id, result: { thread: params.sessionId } })
    } })
  }
  await Promise.all(['a', 'b'].map(sessionId => debug.message({
    method: 'NodeWorker.attachedToWorker',
    params: { sessionId, workerInfo: { workerId: sessionId }, waitingForDebugger: sessionId === 'a' }
  })))
  assert.deepEqual(sent.slice(0, 2), [['a', 1, 'Debugger.enable'], ['b', 1, 'Debugger.enable']])
  assert.deepEqual(sent.filter(x => x[2] === 'Runtime.runIfWaitingForDebugger'), [['a', 3, 'Runtime.runIfWaitingForDebugger']])
  debug.cycle()
  assert.equal(debug.current.label, 'Worker a')
  assert.equal((await debug.current.call('Debugger.pause')).thread, 'a')
  debug.toggle('/vol/app/main.js', 5)
  debug.cycle()
  assert(debug.current.has('/vol/app/main.js', 5))
  assert.notEqual(debug.current.scripts, debug.scripts)
  await debug.message({ method: 'NodeWorker.detachedFromWorker', params: { sessionId: 'b' } })
  assert.equal(debug.current, debug)
  assert.equal(debug.workers.size, 1)
})

test('tsconfig selection stays inside the package and emit lookup uses the actual inline map', async t => {
  const { debugConfig, emittedEntry } = await import('../userspace/code/node-session.mjs')
  const root = mkdtempSync(join(tmpdir(), 'code-build-'))
  t.after(() => rmSync(root, { recursive: true }))
  const output = join(root, 'out')
  mkdirSync(output)
  assert.equal(debugConfig(root), undefined)
  const pkg = join(root, 'package.json')
  const config = join(root, 'tsconfig.local.json')
  writeFileSync(config, '{}')
  writeFileSync(pkg, JSON.stringify({ srvrCode: { tsconfig: 'tsconfig.local.json' } }))
  assert.equal(debugConfig(root), config)
  symlinkSync('/etc/hosts', join(root, 'other.json'))
  writeFileSync(pkg, JSON.stringify({ srvrCode: { tsconfig: 'other.json' } }))
  assert.throws(() => debugConfig(root), /inside this package/)
  const file = join(output, 'api.js')
  const map = Buffer.from(JSON.stringify({ sources: ['../src/api.ts'] })).toString('base64')
  writeFileSync(file, '//# sourceMappingURL=data:application/json;base64,' + map)
  assert.equal(emittedEntry(root, join(root, 'src/api.ts'), output, [file]), file)
  assert.throws(() => emittedEntry(root, join(root, 'api.ts'), output, [file]), /not emitted/)
})

test('npm workspace membership bounds solution selection and respects exclusions', async t => {
  const { workspaceRoot, solutionConfig } = await import('../userspace/code/node-session.mjs')
  const root = mkdtempSync(join(tmpdir(), 'code-workspace-'))
  t.after(() => rmSync(root, { recursive: true }))
  const orders = join(root, 'packages/orders')
  const other = join(root, 'packages/unrelated')
  for (const dir of [orders, other]) mkdirSync(dir, { recursive: true })
  writeFileSync(join(root, 'package.json'), JSON.stringify({
    workspaces: { packages: ['./packages/*', '!packages/unrelated'] }
  }))
  const config = join(root, 'tsconfig.json')
  writeFileSync(config, '{}')
  for (const dir of [orders, other]) {
    writeFileSync(join(dir, 'package.json'), JSON.stringify({ srvrCode: { build: '../../tsconfig.json' } }))
  }
  assert.equal(workspaceRoot(orders), root)
  assert.equal(workspaceRoot(other), other)
  assert.equal(solutionConfig(orders, workspaceRoot(orders)), config)
  assert.throws(() => solutionConfig(other, workspaceRoot(other)), /inside the workspace/)
})

test('remote loading keeps divergent scripts in memory, skips unrelated files and clears on detach', async t => {
  const { Debugger } = await import('../userspace/code/debug.mjs')
  const root = mkdtempSync(join(tmpdir(), 'code-source-'))
  t.after(() => rmSync(root, { recursive: true }))
  const debug = new Debugger(() => {}, () => {})
  debug.project = root
  const local = join(root, 'shared.js')
  writeFileSync(local, 'const x = 1')
  const target = debug.target = { remoteRoot: '/srv/shop', sources: new Map(), sourceBytes: 0 }
  const requests = []
  debug.call = async (method, { scriptId }) => {
    if (method === 'Debugger.getScriptSource') {
      requests.push(scriptId)
      return { scriptSource: 'const x = ' + scriptId }
    }
    if (method === 'Debugger.getPossibleBreakpoints') return { locations: [] }
    assert.fail(method)
  }
  const load = (name, id, length = 11) => debug.message({ method: 'Debugger.scriptParsed',
    params: { url: 'file:///srv/shop/' + name, scriptId: id, length } })
  await load('shared.js', '1')
  assert(debug.scripts.has(local))
  await load('shared.js', '2')
  await load('missing.js', '3')
  await load('../outside.js', '4')
  await load('node_modules/lib.js', '5')
  await load('large.js', '6', 3000000)
  assert.deepEqual(requests, ['1', '2', '3'])
  assert.equal(target.sources.get('remote:/shared.js').text, 'const x = 2')
  assert.equal(target.sources.get('remote:/missing.js').text, 'const x = 3')
  debug.points.set('remote:/shared.js', new Set([0]))
  debug.ws = { readyState: 1, send () {}, close () {} }
  debug.disconnect()
  assert(!debug.points.has('remote:/shared.js'))
  assert.equal(debug.scripts.size, 0)
  assert.equal(readFileSync(local, 'utf8'), 'const x = 1')
  assert(!existsSync(join(root, 'missing.js')))
})

test('workspace startup registers sibling JS and emitted TS URLs before scripts load', async () => {
  const { Debugger } = await import('../userspace/code/debug.mjs')
  const debug = new Debugger(() => {}, () => {})
  const entry = '/shop/packages/orders/app.js'
  const sibling = '/shop/packages/pricing/src/price.ts'
  const site = { url: 'file:///shop/packages/pricing/dist/price.js', lineNumber: 8, columnNumber: 4 }
  debug.project = '/shop'
  debug.target = { compiled: new Map([[sibling, new Map([[3, site]])]]) }
  const calls = []
  debug.call = async (method, params) => {
    calls.push([method, params])
    return { breakpointId: 'id-' + calls.length }
  }
  debug.toggle(entry, 1)
  debug.toggle(sibling, 3)
  debug.toggle('/other/unknown.js', 0)
  await debug.prepareImports()
  assert.deepEqual(calls, [
    ['Debugger.setBreakpointByUrl', { url: 'file:///shop/packages/orders/app.js', lineNumber: 1, columnNumber: 0 }],
    ['Debugger.setBreakpointByUrl', site]
  ])
  assert.equal(debug.bound(sibling, 3), false)
  debug.toggle(sibling, 3)
  await debug.scripts.get(sibling).queue
  assert.deepEqual(calls.at(-1), ['Debugger.removeBreakpoint', { breakpointId: 'id-2' }])
})

test('solution index keeps unchanged outputs and invalidates incomplete builds', async t => {
  const { solutionIndex } = await import('../userspace/code/node-session.mjs')
  const root = mkdtempSync(join(tmpdir(), 'code-incremental-'))
  t.after(() => rmSync(root, { recursive: true }))
  const solution = join(root, 'tsconfig.json')
  const files = ['price.js', 'order.js', 'price.d.ts', 'order.tsbuildinfo'].map(name => join(root, name))
  for (const file of files) writeFileSync(file, '')
  const index = () => solutionIndex(root, solution)
  assert.deepEqual(index().files, [])
  index().save(files)
  assert.deepEqual(index().files, files)
  rmSync(files[0])
  assert.deepEqual(index().files, [])
})

test('remote inline source maps identify bundled sources by full path and keep positions zero based', async () => {
  const { remoteMappings, sidecarURL } = await import('../userspace/code/debug.mjs')
  const payload = { version: 3, sourceRoot: '../src', sources: ['a/index.ts', 'b/index.ts', '../../other.ts'],
    sourcesContent: ['one', 'two', 'three'], names: [], mappings: 'AACA;ACCA' }
  const inline = 'data:application/json;base64,' + Buffer.from(JSON.stringify(payload)).toString('base64')
  const sources = await remoteMappings({ remoteRoot: '/app' }, '/app/dist/main.js', inline)
  assert.deepEqual(sources.map(s => s.path), ['/app/src/a/index.ts', '/app/src/b/index.ts'])
  assert.deepEqual(sources[0].map({ lineNumber: 0, columnNumber: 0 }), { line: 1, character: 0 })
  assert.equal(sources[0].map({ lineNumber: 1, columnNumber: 0 }), undefined)
  assert.deepEqual(sources[1].map({ lineNumber: 1, columnNumber: 0 }), { line: 2, character: 0 })
  assert.equal(sidecarURL('https://example.test/maps', 'a b/main.js.map').href,
    'https://example.test/maps/a%20b/main.js.map')
  assert.throws(() => sidecarURL('https://example.test/maps', '../file.map'))
  assert.deepEqual(await remoteMappings({ remoteRoot: '/app' }, '/app/main.js', 'main.js.map'), [])
})

test('watch mode debounces edits, ignores dist, survives failed builds and stops while idle', { timeout: 8000 }, async t => {
  const { NodeSession } = await import('../userspace/code/node-session.mjs')
  const root = mkdtempSync(join(tmpdir(), 'code-watch-'))
  t.after(() => rmSync(root, { recursive: true }))
  mkdirSync(join(root, 'dist'))
  const path = join(root, 'main.ts')
  writeFileSync(path, 'original')
  let attempts = 0
  const session = new NodeSession({ width: 1200, height: 900 }, {}, { project: root, path, base: 'main.ts' },
    (_, status) => {
      if (!status?.startsWith('Watching')) return
      if (attempts === 1) {
        writeFileSync(path, 'edit')
        writeFileSync(path, 'fixed')
      } else {
        writeFileSync(join(root, 'dist/main.js'), 'compiled')
        setTimeout(() => session.stop(), 600)
      }
    }, false)
  t.after(() => session.stop())
  session.launch = async () => { session.result = ++attempts === 1 ? 'TypeScript exit 1' : 'exit 0' }
  session.closed = session.run(true)
  await session.closed
  assert.equal(attempts, 2)
  assert.equal(session.result, 'Stopped')
})

test('changing a mapped condition to a logpoint removes the old binding and never pauses', async () => {
  const { Debugger } = await import('../userspace/code/debug.mjs')
  const debug = new Debugger(() => {}, () => {})
  const file = '/shop/price.ts'
  const calls = []
  debug.call = async (method, params) => {
    calls.push({ method, params })
    return { breakpointId: 'point-' + calls.length }
  }
  const script = { sites: [{ scriptId: '1', lineNumber: 8, columnNumber: 2 }],
    queue: Promise.resolve(), bindings: new Map(), map: () => ({ line: 2 }) }
  debug.scripts.set(file, script)
  debug.setPoint(file, 2, { kind: 'Condition', expression: 'units > 3' })
  await script.queue
  debug.setPoint(file, 2, { kind: 'Logpoint', expression: 'units * 2' })
  await script.queue
  const { runInNewContext } = await import('node:vm')
  assert.equal(runInNewContext(calls[0].params.condition, { units: 2 }), false)
  assert.equal(runInNewContext(calls[0].params.condition, { units: 4 }), true)
  assert.deepEqual(calls[1], { method: 'Debugger.removeBreakpoint', params: { breakpointId: 'point-1' } })
  const logs = []
  assert.equal(calls[2].method, 'Runtime.addBinding')
  const name = calls[2].params.name
  const events = []
  assert.equal(runInNewContext(calls[3].params.condition, {
    [name]: payload => events.push({ method: 'Runtime.bindingCalled', params: { name, payload } }),
    units: 4, console: { log: (...args) => logs.push(args) }
  }), false)
  assert.deepEqual(logs, [['[Logpoint price.ts:3]', 8]])
  await debug.message(events[0])
  const point = debug.point(file, 2)
  assert.equal(debug.count(point), 1)
  debug.toggle(file, 2)
  await script.queue
  await debug.message(events[0])
  assert.equal(debug.count(point), 1)
})

test('evaluate targets the selected caller and drops replies after resume', async () => {
  const { Debugger } = await import('../userspace/code/debug.mjs')
  const updates = []
  const debug = new Debugger(status => updates.push(status), () => {})
  const frame = callFrameId => ({ callFrameId, file: 'order.ts', pos: { line: 2 }, scopes: [] })
  debug.pause = { frames: [frame('price'), frame('order')] }
  await debug.frame(1)
  debug.call = async (method, params) => {
    assert.equal(method, 'Debugger.evaluateOnCallFrame')
    assert.equal(params.callFrameId, 'order')
    assert.equal(params.throwOnSideEffect, true)
    assert.equal(params.silent, true)
    return { result: { type: 'number', value: 0 } }
  }
  await debug.evaluate('units - 12')
  assert.equal(debug.pause.vars[0].value, '0')
  debug.call = async () => ({ exceptionDetails: { exception: { description: 'ReferenceError: missing\nstack' } } })
  await debug.evaluate('missing')
  assert.equal(updates.at(-1), 'Evaluation failed ReferenceError: missing')
  let finish
  debug.call = () => new Promise(resolve => { finish = resolve })
  const pending = debug.evaluate('units')
  await debug.message({ method: 'Debugger.resumed' })
  finish({ result: { type: 'number', value: 12 } })
  await pending
  assert.equal(updates.at(-1), 'Debug running')
})

test('debug settings restore local points, watches and exception mode across launches', async t => {
  const { Debugger, debugSettings } = await import('../userspace/code/debug.mjs')
  const root = mkdtempSync(join(tmpdir(), 'code-state-'))
  t.after(() => rmSync(root, { recursive: true, force: true }))
  const project = join(root, 'shop')
  mkdirSync(project)
  const file = join(project, 'order.ts')
  const path = join(root, 'debug-state.json')
  writeFileSync(file, 'price()')
  const open = () => new Debugger(() => {}, () => {}, debugSettings(path, root, [project]))
  const first = open()
  first.toggle(file, 0)
  first.setPoint(file, 1, { kind: 'Condition', expression: 'units > 3' })
  first.setPoint(file, 2, { kind: 'Logpoint', expression: 'units * rate' })
  first.toggle('remote:/report.ts', 1)
  first.toggle(join(root, 'other.ts'), 2)
  await first.setWatch(0, 'total')
  await first.cycleExceptions()
  const second = open()
  assert.deepEqual([...second.points.keys()], [file])
  assert.deepEqual(second.points.get(file), first.points.get(file))
  assert.deepEqual(second.settings.watches, ['total'])
  assert.equal(second.settings.exceptions, 'uncaught')
  second.toggle(file, 0)
  await second.setWatch(0, 'units')
  assert.deepEqual(open().settings.watches, ['units'])
  await second.setWatch(0, '')
  assert.deepEqual(open().settings.watches, [])
  assert.equal(open().has(file, 0), false)
  rmSync(file)
  symlinkSync(path, file)
  assert.equal(open().points.size, 0)
  writeFileSync(path, '{bad')
  const invalid = open()
  invalid.toggle(file, 1)
  assert.match(invalid.settings.error, /Cannot load/)
  assert.equal(readFileSync(path, 'utf8'), '{bad')
})

test('watches follow the frame and isolate unavailable bindings without hiding locals', async () => {
  const { Debugger } = await import('../userspace/code/debug.mjs')
  const debug = new Debugger(() => {}, () => {})
  await debug.setWatch(0, 'units')
  await debug.setWatch(1, 'missing')
  debug.call = async (method, params) => {
    if (method === 'Runtime.getProperties') return { result: [{ name: 'local', value: { type: 'number', value: 12 } }] }
    assert.equal(method, 'Debugger.evaluateOnCallFrame')
    assert(params.throwOnSideEffect)
    if (params.expression.includes('missing')) return { exceptionDetails: { text: 'ReferenceError' } }
    return { result: { type: 'number', value: params.callFrameId === 'a' ? 1 : 2 } }
  }
  const frame = callFrameId => ({ callFrameId, file: 'a.js', pos: { line: 1 },
    scopes: [{ type: 'local', object: { objectId: 'local' } }] })
  debug.pause = { frames: [frame('a'), frame('b')] }
  await debug.frame(0)
  assert.deepEqual(debug.pause.vars.map(item => item.value), ['1', 'ReferenceError', '12'])
  await debug.frame(1)
  assert.equal(debug.pause.vars[0].value, '2')
  await debug.setWatch(1, '')
  assert.deepEqual(debug.pause.vars.map(item => item.value), ['2', '12'])
})

test('exception filters reach active workers and unmapped promise rejections stay paused', async () => {
  const { Debugger } = await import('../userspace/code/debug.mjs')
  const debug = new Debugger(() => {}, () => {})
  const states = []
  debug.ws = { readyState: 1 }
  debug.call = async (method, { state }) => {
    assert.equal(method, 'Debugger.setPauseOnExceptions')
    states.push(state)
  }
  debug.workers.set('1', { ws: debug.ws, call: debug.call })
  for (let i = 0; i < 3; i++) await debug.cycleExceptions()
  assert.deepEqual(states, ['uncaught', 'uncaught', 'all', 'all', 'none', 'none'])
  debug.entrySteps = 4
  await debug.message({ method: 'Debugger.paused', params: {
    reason: 'promiseRejection', data: { description: 'Error: rejected\n stack' }, callFrames: [{ location: {} }]
  } })
  assert.equal(debug.pause.exception, 'Error: rejected')
})

test('breakpoint relocation follows statements across insertions, splits and removals', async () => {
  const { movePoints } = await import('../userspace/code/debug.mjs')
  const log = { kind: 'Logpoint', expression: 'units' }
  const stop = { kind: 'Condition', expression: 'units', from: 3, disabled: true }
  const points = new Map([[1, log], [2, stop]])
  const source = 'start()\r\n  log()\r\n  stop()\r\n'
  const at = source.indexOf('log')
  assert.deepEqual([...movePoints(points, source, at, at, '\r\n\r\n')], [[3, log], [4, stop]])
  assert.deepEqual([...movePoints(points, source, at + 5, at + 5, '\r\n')], [[1, log], [3, stop]])
  assert.deepEqual([...movePoints(points, source, at - 2, source.indexOf('stop') - 2, '')], [[1, stop]])
  assert.equal(movePoints(points, source, at, at + 3, 'trace'), points)
  assert.equal(movePoints(points, source, 0, 0, '\n').get(3), stop)
})

test('hit threshold counts matching inspector stops and never swallows exceptions or unknown stops', async () => {
  const { Debugger } = await import('../userspace/code/debug.mjs')
  const debug = new Debugger(() => {}, () => {})
  const point = { kind: 'Condition', expression: 'n', from: 2 }
  const calls = []
  debug.call = async method => calls.push(method)
  debug.scripts.set('/shop/a.js', { bindings: new Map([[4, { point, breakpointId: 'id' }]]) })
  const event = { method: 'Debugger.paused', params: { reason: 'other', hitBreakpoints: ['id'], callFrames: [] } }
  await debug.message(event)
  assert.deepEqual(calls, ['Debugger.resume'])
  assert.equal(debug.count(point), 1)
  await debug.message(event)
  assert.ok(debug.pause)
  assert.equal(debug.count(point), 2)
  debug.hits.delete(point)
  assert.equal(debug.skipHit({ ...event.params, reason: 'exception' }), false)
  debug.hits.delete(point)
  assert.equal(debug.skipHit({ ...event.params, hitBreakpoints: ['id', 'unknown'] }), false)
  assert.equal(debug.skipHit({ reason: 'other', hitBreakpoints: [] }), false)
})

test('disabled points and thresholds survive relaunch, dirty coordinates and hit counts do not', async t => {
  const { Debugger, debugSettings } = await import('../userspace/code/debug.mjs')
  const dir = mkdtempSync(join(tmpdir(), 'code-points-'))
  t.after(() => rmSync(dir, { recursive: true, force: true }))
  const path = join(dir, 'state.json')
  const file = join(dir, 'price.js')
  writeFileSync(file, 'price()')
  const open = () => new Debugger(() => {}, () => {}, debugSettings(path, dir, [dir]))
  const debug = open()
  const point = { kind: 'Breakpoint', disabled: true, from: 5 }
  debug.setPoint(file, 0, point)
  debug.hits.set(point, 3)
  debug.settings.unsaved.set(file, debug.points.get(file))
  debug.points.set(file, new Map([[1, point]]))
  debug.persist()
  const next = open()
  assert.deepEqual(next.entries(), [{ file, line: 0, point }])
  assert.equal(next.count(next.point(file, 0)), 0)
  const calls = []
  next.project = dir
  next.target = {}
  next.call = async method => { calls.push(method); return { breakpointId: 'saved' } }
  await next.prepareImports()
  assert.deepEqual(calls, [])
  next.setPoint(file, 0, { ...point, disabled: false })
  await next.scripts.get(file).queue
  next.setPoint(file, 0, point)
  await next.scripts.get(file).queue
  assert.deepEqual(calls, ['Debugger.setBreakpointByUrl', 'Debugger.removeBreakpoint'])
})

test('disk anchors survive multi-hunk edits between launches without persisting source text', async t => {
  const { Debugger, debugSettings } = await import('../userspace/code/debug.mjs')
  const dir = mkdtempSync(join(tmpdir(), 'disk-points-'))
  t.after(() => rmSync(dir, { recursive: true, force: true }))
  const file = join(dir, 'shipping.js')
  const state = join(dir, 'settings.json')
  const open = () => new Debugger(() => {}, () => {}, debugSettings(state, dir, [dir]))
  writeFileSync(file, 'begin()\nconst fee = quote()\nreturn fee\n')
  const debug = open()
  debug.setPoint(file, 1, { kind: 'Condition', expression: 'ready', from: 2 })
  debug.setPoint(file, 2, { kind: 'Logpoint', expression: 'fee' })
  assert(!readFileSync(state, 'utf8').includes('quote()'))
  writeFileSync(file, '// new\r\nbegin()\r\nconst fee = revisedQuote()\r\n  return fee\r\n// end')
  const reopened = open()
  assert.deepEqual(reopened.point(file, 2), debug.point(file, 1))
  assert.deepEqual(reopened.point(file, 3), debug.point(file, 2))
  reopened.persist()
  assert.deepEqual(open().entries(), reopened.entries())
})

test('external relocation disambiguates repeated statements and disables uncertain matches', async () => {
  const { anchors, relocate } = await import('../userspace/code/external.mjs')
  const point = { kind: 'Breakpoint' }
  const points = new Map([[1, point]])
  const saved = anchors(points, 'first()\ncheck()\nsecond()')
  assert.equal(relocate(points, saved, 'check()\nfirst()\ncheck()\nsecond()').get(2), point)
  assert.equal(relocate(points, saved, 'check()\ncheck()').get(1).disabled, true)
  assert.equal(relocate(points, saved, 'first()\nsecond()').get(1).disabled, true)
})

test('editor directory subscription follows atomic replacement, deletion and recreation', { timeout: 5000 }, async t => {
  const { sourceText, subscriptions } = await import('../userspace/code/external.mjs')
  const { renameSync } = await import('node:fs')
  const dir = mkdtempSync(join(tmpdir(), 'editor-watch-'))
  const file = join(dir, 'edit.js')
  writeFileSync(file, 'initial')
  let next
  const events = subscriptions(path => next.resolve(path), error => next.reject(error))
  t.after(() => { events.close(); rmSync(dir, { recursive: true, force: true }) })
  events.update([file, 'remote:/edit.js'])
  for (const change of [
    () => { writeFileSync(file + '.new', 'replacement'); renameSync(file + '.new', file) },
    () => rmSync(file),
    () => writeFileSync(file, 'recreated'),
    () => writeFileSync(file, 'updated')
  ]) {
    next = Promise.withResolvers()
    change()
    assert.equal(await next.promise, file)
  }
  assert.equal(sourceText(file), 'updated')
  symlinkSync(file, file + '.link')
  assert.throws(() => sourceText(file + '.link'))
})

test('unchanged repeated blocks retain the selected occurrence across reopen', async () => {
  const { anchors, relocate } = await import('../userspace/code/external.mjs')
  const block = 'prepare()\nsubmit()\nfinish()\n'
  const points = new Map([[4, { kind: 'Logpoint', expression: 'order.id' }]])
  const saved = anchors(points, block + block)
  assert.equal(relocate(points, saved, block + block), points)
  assert.equal(relocate(points, saved, block + block + '// footer'), points)
})

test('three-way merge keeps independent, adjacent and identical changes including line endings', async () => {
  const { compare, mergedText } = await import('../userspace/code/merge.mjs')
  const cases = [
    ['a\nb\nc', 'A\nb\nc', 'a\nB\nc', 'A\nB\nc'],
    ['a\nb\n', 'x\na\nb\n', 'a\nb\ny\n', 'x\na\nb\ny\n'],
    ['a\nb\nc', 'a\nc', 'a\nb\nC', 'a\nC'],
    ['a\rb\n', 'a\rb\n', '', ''],
    ['a\r\nb\r\n', 'A\r\nb\r\n', 'a\r\nB\r\n', 'A\r\nB\r\n'],
    ['a\nb', 'a\nx\nb', 'a\nx\nb', 'a\nx\nb'],
    ['a\nb', 'a\nx\nb', 'a\nB', 'a\nx\nB']
  ]
  for (const [base, local, disk, expected] of cases) {
    const review = compare(base, local, disk)
    assert.equal(review.conflicts.length, 0)
    assert.equal(mergedText(review), expected)
  }
})

test('merge requires explicit choices per conflict and keeps both insertions in local-first order', async () => {
  const { compare, mergedText } = await import('../userspace/code/merge.mjs')
  const review = compare('first\nsecond\nthird', 'left\nsecond\nx\nthird', 'right\nsecond\ny\nthird')
  assert.equal(review.conflicts.length, 2)
  review.conflicts[0].choice = 'base'
  assert.throws(() => mergedText(review), /Resolve/)
  review.conflicts[1].choice = 'both'
  assert.equal(mergedText(review), 'first\nsecond\nx\ny\nthird')
  review.conflicts[0].choice = 'local'
  review.conflicts[1].choice = 'disk'
  assert.equal(mergedText(review), 'left\nsecond\ny\nthird')
  const deletion = compare('a\nb\nc', 'a\nc', 'a\nB\nc')
  assert.equal(deletion.conflicts.length, 1)
  deletion.conflicts[0].choice = 'local'
  assert.equal(mergedText(deletion), 'a\nc')
})

test('bounded line diff preserves distinct distant edits across a large common region', async () => {
  const { compare, mergedText } = await import('../userspace/code/merge.mjs')
  const lines = Array.from({ length: 5000 }, (_, i) => 'line ' + i)
  const local = [...lines]
  const disk = [...lines]
  local[1] = 'first'
  local[4999] = 'last'
  disk[2000] = 'middle'
  const review = compare(lines.join('\n'), local.join('\n'), disk.join('\n'))
  local[2000] = 'middle'
  assert.equal(mergedText(review), local.join('\n'))
})

test('relocation retains named declarations when both initializer and nearby lines change', async () => {
  const { anchors, relocate } = await import('../userspace/code/external.mjs')
  const source = 'start()\nconst cost = weight * 2\nend()'
  const changed = 'setup()\n// updated\nconst cost = weight * 3\nfinish()'
  const point = { kind: 'Condition', expression: 'weight', from: 2 }
  const marks = new Map([[1, point]])
  const hints = anchors(marks, source)
  assert.equal(relocate(marks, hints, changed, source).get(2), point)
  assert.equal(relocate(marks, hints, changed).get(2), point)
  assert.equal(relocate(marks, hints, changed + '\nconst cost = 0').get(1).disabled, true)
})

test('variable input uses inspector values without executing expressions', async () => {
  const { variableValue } = await import('../userspace/code/debug.mjs')
  assert.deepEqual(variableValue(' {"items":[null,true,"x"]} '), { value: { items: [null, true, 'x'] } })
  assert.deepEqual(variableValue('undefined'), {})
  for (const text of ['NaN', '-Infinity', 'Infinity', '-0', '10000000000000001n']) {
    assert.deepEqual(variableValue(text), { unserializableValue: text })
  }
  for (const text of ['1e400', '01n', 'x++', 'run()', '']) assert.throws(() => variableValue(text))
})

test('variable edits retain inspector scope indices, refresh stale locals and watches and expire on resume', async () => {
  const { Debugger } = await import('../userspace/code/debug.mjs')
  const debug = new Debugger(() => {}, () => {})
  debug.settings.watches = ['units * 2']
  debug.scripts.set('/src/price.ts', { scriptId: 'a', map: () => ({ line: 1, character: 0 }) })
  let units = 12
  debug.properties = async id => [{ name: id, value: '12' }]
  debug.inspect = async (_, name) => ({ value: String(name === 'units' ? units : units * 2) })
  debug.call = async (method, params) => {
    assert.equal(method, 'Debugger.setVariableValue')
    assert.deepEqual(params, { callFrameId: 'price', variableName: 'units', scopeNumber: 2, newValue: { value: 15 } })
    units = params.newValue.value
  }
  const scopeChain = ['with', 'block', 'local'].map(type => ({ type, object: { objectId: type === 'local' ? 'units' : type } }))
  await debug.message({ method: 'Debugger.paused', params: { callFrames: [
    { location: { scriptId: 'a' }, callFrameId: 'price', scopeChain }
  ] } })
  const { frame, vars } = debug.pause
  for (const item of vars.slice(0, 2)) await assert.rejects(debug.editVariable(frame, item, '15'), /editable/)
  await debug.editVariable(frame, vars[2], '15')
  assert.deepEqual(debug.pause.vars.map(v => v.value), ['30', '12', '15'])
  assert.equal(debug.pause.selected, 2)
  const current = debug.pause.vars[2]
  await debug.message({ method: 'Debugger.resumed' })
  await assert.rejects(debug.editVariable(frame, current, '15'), /editable/)
})

test('exception details include mapped locations and safe fields alongside runtime frames', async () => {
  const { Debugger } = await import('../userspace/code/debug.mjs')
  const debug = new Debugger(() => {}, () => {})
  debug.urls.set('r', 'node:events')
  debug.scripts.set('/src/order.ts', { scriptId: 'a', map: () => ({ line: 7, character: 2 }) })
  debug.call = async (method, params) => {
    assert.equal(method, 'Runtime.getProperties')
    assert.equal(params.objectId, 'error')
    return { result: [{ name: 'code', value: { type: 'string', value: 'E_LIMIT' } }, { name: 'hidden', get: {} }] }
  }
  await debug.message({ method: 'Debugger.paused', params: { reason: 'promiseRejection',
    data: { objectId: 'error', description: 'Error: limit\n    at order', uncaught: true },
    callFrames: [{ location: { scriptId: 'r', lineNumber: 5 } },
      { functionName: 'order', location: { scriptId: 'a' }, scopeChain: [] }] } })
  assert.deepEqual(debug.pause.stack.map(row => [row.file, row.index]), [['node:events', undefined], ['/src/order.ts', 0]])
  assert.deepEqual(await debug.exceptionRows(), ['Promise rejection   /   Uncaught', 'Error: limit', 'code   E_LIMIT',
    '', 'PROJECT FRAMES', 'order   /src/order.ts:8:3', '', 'RUNTIME STACK', '    at order'])
})

test('bulk point operations synchronize each affected file once and scope count resets', async () => {
  const { Debugger } = await import('../userspace/code/debug.mjs')
  const debug = new Debugger(() => {}, () => {})
  const log = { kind: 'Logpoint', expression: 'units', from: 3 }
  debug.points.set('a', new Map([[1, log], [2, { kind: 'Breakpoint' }]]))
  debug.points.set('b', new Map([[3, { kind: 'Breakpoint' }]]))
  debug.hits.set(log, 4)
  let saves = 0
  debug.settings.save = () => saves++
  const synced = []
  debug.workers.set('worker', { sync: file => synced.push(file) })
  debug.updatePoints('a', 'disable')
  assert.deepEqual(debug.point('a', 1), { ...log, disabled: true })
  assert.equal(debug.point('b', 3).disabled, undefined)
  debug.updatePoints(undefined, 'enable')
  assert.equal(debug.count(debug.point('a', 1)), 4)
  debug.updatePoints('a', 'reset')
  assert.equal(debug.count(debug.point('a', 1)), 0)
  debug.updatePoints('a', 'clear')
  assert.deepEqual(debug.entries().map(row => row.file), ['b'])
  assert.deepEqual(synced, ['a', 'a', 'b', 'a'])
  assert.equal(saves, 3)
})

test('nested property writes preserve unusual keys, refresh watches and reselect the edited field', async () => {
  const { Debugger } = await import('../userspace/code/debug.mjs')
  const debug = new Debugger(() => {}, () => {})
  const key = 'a.b["x"]'
  const item = { [key]: 2 }
  let getterCalls = 0
  Object.defineProperty(item, 'accessor', { get () { getterCalls++ } })
  const frame = { file: 'test.js', pos: { line: 1 }, callFrameId: 'f',
    scopes: [{ type: 'local', object: { objectId: 'scope' } }] }
  debug.pause = { frames: [frame] }
  debug.settings.watches = ['total']
  const ref = (name, objectId) => ({ name, writable: true, value: { objectId, type: 'object' } })
  debug.call = async (method, args) => {
    if (method === 'Debugger.evaluateOnCallFrame') {
      assert.equal(args.callFrameId, 'f')
      assert.equal(args.throwOnSideEffect, true)
      return { result: { type: 'number', value: item[key] * 2 } }
    }
    if (method === 'Runtime.getProperties') {
      assert.equal(args.ownProperties, true)
      if (args.objectId === 'scope') return { result: [ref('items', 'array')] }
      if (args.objectId === 'array') return { result: [ref('0', 'item')] }
      assert.equal(args.objectId, 'item')
      return { result: [{ name: key, writable: true, value: { type: 'number', value: item[key] } },
        { name: 'fixed', writable: false, value: { type: 'number', value: 1 } },
        { name: 'accessor', get: {} }] }
    }
    assert.equal(method, 'Runtime.callFunctionOn')
    assert.equal(args.objectId, 'item')
    assert.deepEqual(args.arguments, [{ value: key }, { value: 4 }])
    assert(!args.functionDeclaration.includes(key))
    const apply = Function('return (' + args.functionDeclaration + ')')()
    assert.equal(apply.call(item, 'accessor', 1), false)
    assert.equal(apply.call(item, 'missing', 1), false)
    return { result: { value: apply.call(item, ...args.arguments.map(arg => arg.value)) } }
  }
  await debug.frame(0)
  await debug.expand()
  debug.pause.selected++
  await debug.expand()
  assert.equal(debug.pause.vars.length, 5)
  await assert.rejects(debug.editVariable(frame, debug.pause.vars[4], '1'), /editable/)
  await debug.editVariable(frame, debug.pause.vars[3], 'total', true)
  assert.equal(item[key], 4)
  assert.equal(debug.pause.vars[0].value, '8')
  assert.equal(debug.pause.selected, 3)
  assert.equal(debug.pause.vars[3].value, '4')
  assert.equal(getterCalls, 0)
})

test('expression edits preserve object identity, reject failed evaluations and ignore late results', async () => {
  const { Debugger } = await import('../userspace/code/debug.mjs')
  const debug = new Debugger(() => {}, () => {})
  const frame = { file: 'test.js', pos: { line: 1 }, callFrameId: 'f',
    scopes: [{ type: 'local', object: { objectId: 'scope' } }] }
  debug.pause = { frames: [frame] }
  debug.properties = async () => [{ name: 'x', value: '1' }]
  await debug.frame(0)
  const writes = []
  debug.call = async (method, args) => {
    if (method === 'Debugger.evaluateOnCallFrame') {
      assert(args.throwOnSideEffect)
      if (args.expression.includes('++')) return { exceptionDetails: { text: 'side effect' } }
      return { result: { type: 'object', objectId: 'other' } }
    }
    assert.equal(method, 'Debugger.setVariableValue')
    writes.push(args.newValue)
  }
  await assert.rejects(debug.editVariable(frame, debug.pause.vars[0], 'x++', true), /side effect/)
  await debug.editVariable(frame, debug.pause.vars[0], 'other', true)
  let resolve
  debug.readExpression = () => new Promise(done => { resolve = done })
  const pending = debug.editVariable(frame, debug.pause.vars[0], 'other', true)
  await debug.message({ method: 'Debugger.resumed' })
  resolve({ result: { type: 'number', value: 0 } })
  await pending
  assert.deepEqual(writes, [{ objectId: 'other' }])
})

test('cyclic output stays bounded and replacing an evaluation removes the entire subtree', async () => {
  const { Debugger } = await import('../userspace/code/debug.mjs')
  const debug = new Debugger(() => {}, () => {})
  debug.pause = { frame: { callFrameId: 'f' }, vars: [{ name: 'local' }] }
  debug.inspect = async () => ({ value: 'Object', id: 'cycle' })
  debug.properties = async () => [{ name: 'self', id: 'cycle' }]
  await debug.evaluate('first')
  for (let i = 0; i < 9; i++) {
    debug.pause.selected = i
    await debug.expand()
  }
  assert.equal(debug.pause.vars.length, 10)
  await debug.evaluate('second')
  assert.deepEqual(debug.pause.vars.map(v => v.name), ['second', 'local'])
})

test('console completion uses own data descriptors, follows indexes and never executes input', async () => {
  const { Debugger, completions } = await import('../userspace/code/debug.mjs')
  const debug = new Debugger(() => {}, () => {})
  debug.pause = { vars: [
    { name: 'items', id: 'array', scope: 'local' }, { name: 'ignore', watch: true },
    { name: 'inner', parent: {} }, { name: 'invoice', scope: 'closure' }
  ] }
  const reads = []
  debug.call = async (method, params) => {
    assert.equal(method, 'Runtime.getProperties')
    assert(params.ownProperties)
    reads.push(params.objectId)
    if (params.objectId === 'array') return { result: [{ name: '0', value: { type: 'object', objectId: 'item' } }] }
    return { result: [{ name: 'kg', value: { type: 'number', value: 2 } }, { name: 'key', get: {} },
      { name: 'key-name', value: { type: 'string', value: 'x' } }] }
  }
  assert.deepEqual((await completions(debug, 'i')).names, ['invoice', 'items'])
  assert.deepEqual(await completions(debug, '2 * items[0].k'), { start: 13, names: ['kg'] })
  assert.equal(await completions(debug, 'run().k'), undefined)
  assert.equal(await completions(debug, 'items[x++].k'), undefined)
  assert.deepEqual(reads, ['array', 'item'])
})

test('console cycles matches at the cursor and recalls frame expressions without caching results', async () => {
  const { Debugger } = await import('../userspace/code/debug.mjs')
  const debug = new Debugger(() => {}, () => {})
  const repl = debug.console
  const vars = ['rate', 'rebate'].map(name => ({ name, scope: 'local' }))
  const pause = id => ({ vars, frame: { callFrameId: id, file: id + '.ts', pos: { line: 2 } } })
  debug.pause = pause('a')
  debug.call = async (method, params) => {
    assert.equal(method, 'Debugger.evaluateOnCallFrame')
    assert.equal(params.expression, '(rate*2\n)')
    assert.equal(params.throwOnSideEffect, true)
    return { result: { type: 'number', value: params.callFrameId === 'a' ? 12 : 18 } }
  }
  repl.open()
  for (const ch of 'r*2') await repl.key(0, ch)
  await repl.key(80)
  await repl.key(80)
  await repl.key(43)
  assert.equal(debug.pause.console.input, 'rate*2')
  await repl.key(43)
  assert.equal(debug.pause.console.input, 'rebate*2')
  await repl.key(43, '', false, true)
  await repl.key(40)
  assert.equal(repl.entries[0].value, '12')
  debug.pause = pause('b')
  repl.open()
  await repl.key(0, 'x')
  await repl.key(82)
  assert.equal(debug.pause.console.input, 'rate*2')
  await repl.key(81)
  assert.equal(debug.pause.console.input, 'x')
  await repl.key(82)
  await repl.key(40)
  assert.deepEqual(repl.entries.map(e => [e.file, e.value]), [['a.ts:3', '12'], ['b.ts:3', '18']])
  assert.deepEqual(repl.history, ['rate*2'])
  await repl.key(15, '', true)
  assert.equal(repl.entries.length, 0)
  await repl.key(82)
  assert.equal(debug.pause.console.input, 'rate*2')
  debug.clear('Disconnected')
  assert.deepEqual(debug.console.history, [])
})

test('console bounds errors and history and discards asynchronous replies after close or resume', async () => {
  const { Debugger } = await import('../userspace/code/debug.mjs')
  const debug = new Debugger(() => {}, () => {})
  debug.pause = { vars: [{ scope: 'local', name: 'obj', id: 'obj' }], frame: { file: 'a.js', pos: { line: 0 } } }
  const repl = debug.console
  repl.open()
  debug.inspect = async () => ({ error: 'ReferenceError' })
  for (let i = 0; i < 101; i++) {
    await repl.key(0, 'x' + i)
    await repl.key(40)
  }
  assert.equal(repl.entries.length, 100)
  assert.equal(repl.history[0], 'x1')
  assert.equal(repl.entries[0].failed, true)
  let finish
  debug.properties = () => new Promise(resolve => { finish = resolve })
  await repl.key(0, 'obj.')
  const completion = repl.key(43)
  await repl.key(41)
  repl.open()
  finish([{ name: 'late' }])
  await completion
  assert.equal(debug.pause.console.input, '')
  debug.inspect = () => new Promise(resolve => { finish = resolve })
  await repl.key(0, 'late')
  const pending = repl.key(40)
  await debug.message({ method: 'Debugger.resumed' })
  finish({ value: 'stale' })
  await pending
  assert.equal(repl.history.at(-1), 'x100')
})
