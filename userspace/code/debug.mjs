// Keep locations from Chromium and the Node inspector zero-based
// until displaying them. Only evaluate expressions on explicit user requests.
import { randomUUID } from 'node:crypto'
import { anchors, relocate, sourceText } from './external.mjs'
import { createRequire, SourceMap } from 'node:module'
import { fileURLToPath, pathToFileURL } from 'node:url'
import { basename, dirname, relative, resolve, sep } from 'node:path'
import { readFileSync, realpathSync, statSync, mkdtempSync, renameSync, rmSync, writeFileSync } from 'node:fs'

export function projectFile (project, origin, url) {
  if (!url.startsWith(origin + '/')) return
  const path = decodeURIComponent(new URL(url).pathname)
  if (!/\.[cm]?[jt]sx?$/.test(path) || /\/(node_modules|@fs|@id|@vite|dist)\//.test(path)) return
  const file = resolve(project, '.' + path)
  if (file.startsWith(project + sep)) return file
}

// Only open files inside the launched workspace. For emitted TypeScript,
// follow the compiler's single-source inline map relative to the output.
export function nodeFile (project, url, mapURL, output) {
  if (!url.startsWith('file:')) return
  let file = fileURLToPath(url)
  if (!file.startsWith(project + sep) || !/\.[cm]?js$/.test(file)) return
  if (output && file.startsWith(output + sep) && (mapURL || output !== project)) {
    const map = inlineMap(mapURL)
    if (map?.sources?.length !== 1) return
    file = resolve(dirname(file), map.sourceRoot || '', map.sources[0])
  }
  if (file.startsWith(project + sep) && !file.includes('/node_modules/') && /\.[cm]?[jt]s$/.test(file)) return file
}

function inlineMap (url) {
  if (!/^data:application\/json[^,]*;base64,/.test(url)) return
  return JSON.parse(Buffer.from(url.slice(url.indexOf(',') + 1), 'base64').toString())
}

export function sourceMapper (url, file) {
  if (!url && /\.[cm]?js$/.test(file)) return ({ lineNumber, columnNumber }) => ({ line: lineNumber, character: columnNumber })
  const payload = inlineMap(url)
  if (!payload) return
  const map = new SourceMap(payload)
  return ({ lineNumber, columnNumber }) => {
    const e = map.findEntry(lineNumber, columnNumber)
    if (e.generatedLine === lineNumber && e.originalSource && basename(e.originalSource.split('?')[0]) === basename(file)) {
      return { line: e.originalLine, character: e.originalColumn }
    }
  }
}

const sourceLimit = 2 * 1024 * 1024

// Map locations are relative to the remote package. Only the operator's
// explicit map server may supply external data, never a script-chosen host.
export function sidecarURL (base, name) {
  const url = new URL(base)
  if (!['http:', 'https:'].includes(url.protocol) || url.username || url.password ||
      url.search || url.hash || !name.endsWith('.map') ||
      name.split('/').some(part => !part || part === '..' || part === '.')) throw new Error('Invalid map location')
  url.pathname = url.pathname.replace(/\/?$/, '/') + name.split('/').map(encodeURIComponent).join('/')
  return url
}

async function loadMap (url) {
  const { get } = await import(url.protocol === 'https:' ? 'node:https' : 'node:http')
  return new Promise((resolve, reject) => {
    const request = get(url, { agent: false }, response => {
      if (response.statusCode !== 200) return request.destroy(new Error('Map unavailable'))
      const chunks = []
      let size = 0
      response.on('error', reject)
      response.on('data', chunk => {
        size += chunk.length
        if (size > sourceLimit) request.destroy(new Error('Map too large'))
        else chunks.push(chunk)
      })
      response.on('end', () => {
        try { resolve(JSON.parse(Buffer.concat(chunks).toString())) } catch (error) { reject(error) }
      })
    })
    const timer = setTimeout(() => request.destroy(new Error('Map timeout')), 10000)
    request.on('error', reject)
    request.on('close', () => clearTimeout(timer))
  })
}

export async function remoteMappings (target, file, url) {
  if (!url || url.length > 3 * sourceLimit / 2) return []
  const root = target.remoteRoot + sep
  let base = dirname(file)
  let payload = inlineMap(url)
  if (!payload && target.mapBase) {
    const sidecar = fileURLToPath(new URL(url, pathToFileURL(file)))
    if (!sidecar.startsWith(root)) return []
    base = dirname(sidecar)
    payload = await loadMap(sidecarURL(target.mapBase, sidecar.slice(root.length)))
  }
  if (payload?.version !== 3 || !payload.sourcesContent || !payload.mappings ||
      !Array.isArray(payload.sources) || payload.sources.length > 64) return []
  const files = payload.sources.map(source => resolve(base, payload.sourceRoot || '', source))
  // Canonical paths distinguish sources with identical basenames in bundles.
  const map = new SourceMap({ ...payload, sourceRoot: '', sources: files })
  const results = []
  for (const [index, path] of files.entries()) {
    const text = payload.sourcesContent[index]
    if (!path.startsWith(root) || path.includes('/node_modules/') || !/\.[cm]?[jt]sx?$/.test(path) ||
        typeof text !== 'string' || !text || text.includes('\0') || Buffer.byteLength(text) > sourceLimit) continue
    results.push({ path, text, map: ({ lineNumber, columnNumber }) => {
      const e = map.findEntry(lineNumber, columnNumber)
      if (e.generatedLine === lineNumber && e.originalSource === path) {
        return { line: e.originalLine, character: e.originalColumn }
      }
    } })
  }
  return results
}

export function variables (descriptors) {
  return descriptors.filter(p => p.value && p.value.type !== 'function').map(({ name, value, writable, symbol }) => ({
    name, value: value.subtype === 'null' ? 'null' : String(value.unserializableValue ?? value.description ?? value.value ?? value.type).slice(0, 110),
    id: value.subtype === 'proxy' ? undefined : value.objectId,
    writable: writable === true && !symbol
  }))
}

export function variableValue (input) {
  const text = input.trim()
  if (text === 'undefined') return {}
  if (['NaN', 'Infinity', '-Infinity', '-0'].includes(text) || /^-?(0|[1-9]\d*)n$/.test(text)) {
    return { unserializableValue: text }
  }
  try {
    const value = JSON.parse(text, (_, v) => {
      if (typeof v === 'number' && !Number.isFinite(v)) throw new Error()
      return v
    })
    return { value }
  } catch { throw new Error('Use JSON, undefined, NaN, Infinity or a BigInt literal') }
}

const exceptionModes = ['none', 'uncaught', 'all']
const validExpression = text => typeof text === 'string' && text.trim() && text.length <= 512 && !/[\x00-\x1f]/.test(text)

// Anchor at the first non-space character. Offsets are UTF-16, just like
// Document.replace, so splitting indentation follows the statement.
export function movePoints (points, text, start, end, insert) {
  if (!points?.size) return points
  const first = text.slice(0, start).split('\n').length - 1
  const last = first + text.slice(start, end).split('\n').length - 1
  const added = insert.split('\n').length - 1
  if (last === first && !added) return points
  const moved = new Map()
  const lines = text.split('\n')
  const column = start - text.lastIndexOf('\n', start - 1) - 1
  for (const [line, point] of [...points].sort(([a], [b]) => a - b)) {
    let next = line
    if (line > last) next += added - (last - first)
    else if (line >= first) {
      const indent = Math.max(0, lines[line]?.search(/\S/) ?? 0)
      if (line === first && column > indent) next = first
      else if (line === last) next = first + added
      else if (line - first < added) next = line
      else continue // Entire marked line removed.
    }
    if (!moved.has(next)) moved.set(next, point)
  }
  return moved
}

// The editor owns this file on the workspace disk. Never import executable
// conditions from project directories or persist inspector-only source URLs.
export function debugSettings (path, root, roots) {
  const state = { points: new Map(), unsaved: new Map(), watches: [], exceptions: 'none' }
  const saved = new Map()
  state.capture = (file, text) => {
    const points = state.points.get(file)
    if (points?.size) saved.set(file, anchors(points, text))
    else saved.delete(file)
  }
  state.reload = (file, text, original) => {
    const points = state.unsaved.get(file) ?? state.points.get(file)
    if (!points) return
    state.unsaved.delete(file)
    state.points.set(file, relocate(points, saved.get(file), text, original))
    state.capture(file, text)
  }
  const local = file => roots.some(dir => file.startsWith(dir + sep)) && file.startsWith(root + sep)
  try {
    if (realpathSync(path) !== path || statSync(path).size > 1024 * 1024) throw new Error('Invalid debugger settings')
    const data = JSON.parse(readFileSync(path, 'utf8'))
    if (data.version !== 1 || !Array.isArray(data.points) || !Array.isArray(data.watches) ||
        !exceptionModes.includes(data.exceptions)) throw new Error('Unknown debugger settings')
    state.exceptions = data.exceptions
    state.watches = [...new Set(data.watches.filter(validExpression))].slice(0, 16)
    for (const item of data.points) {
      if (typeof item?.file !== 'string') continue
      const { kind, line, expression } = item
      const file = resolve(root, item.file)
      if (!local(file) || relative(root, file) !== item.file || !Number.isSafeInteger(line) || line < 0) continue
      if (kind !== 'Breakpoint' && (!['Condition', 'Logpoint'].includes(kind) || !validExpression(expression))) continue
      try { if (realpathSync(file) !== file || !statSync(file).isFile()) continue } catch { continue }
      if (!state.points.has(file)) state.points.set(file, new Map())
      const point = kind === 'Breakpoint' ? { kind } : { kind, expression }
      if (item.disabled === true) point.disabled = true
      if (kind !== 'Logpoint' && Number.isSafeInteger(item.from) && item.from > 1) point.from = item.from
      state.points.get(file).set(line, point)
      if (Array.isArray(item.anchor) && [3, 6].includes(item.anchor.length) &&
          item.anchor.every(value => typeof value === 'string' && /^(?:[a-f0-9]{24})?$/.test(value))) {
        if (!saved.has(file)) saved.set(file, new Map())
        saved.get(file).set(line, item.anchor)
      }
    }
    for (const file of state.points.keys()) {
      try { state.reload(file, sourceText(file)) } catch { state.points.delete(file) }
    }
  } catch (error) {
    if (error.code !== 'ENOENT') {
      state.error = 'Cannot load debugger settings: ' + error.message
      return state
    }
  }
  state.save = () => {
    const points = []
    for (const [file, lines] of state.points) {
      if (!local(file)) continue
      const current = state.unsaved.get(file) ?? lines
      let hints = saved.get(file)
      if ([...current.keys()].some(line => !hints?.has(line))) {
        try {
          const fresh = anchors(current, sourceText(file))
          if (!hints) saved.set(file, hints = new Map())
          for (const [line, anchor] of fresh) if (!hints.has(line)) hints.set(line, anchor)
        } catch { /* A deleted file may still have an open buffer. */ }
      }
      for (const [line, point] of current) points.push({ file: relative(root, file), line, ...point, anchor: hints?.get(line) })
    }
    const data = JSON.stringify({ version: 1, points, watches: state.watches, exceptions: state.exceptions })
    if (Buffer.byteLength(data) > 1024 * 1024) throw new Error('Debugger settings too large')
    const temp = mkdtempSync(path + '-')
    try {
      writeFileSync(temp + '/settings', data, { mode: 0o600 })
      renameSync(temp + '/settings', path)
    } finally { rmSync(temp, { recursive: true, force: true }) }
  }
  return state
}

export class Debugger {
  constructor (change, locate, settings = { points: new Map(), watches: [], exceptions: 'none' }) {
    this.change = change
    this.locate = locate
    this.loading = new Set()
    this.workers = new Map()
    this.current = this
    this.console = new DebugConsole(this)
    this.hits = new WeakMap()
    this.settings = settings
    this.points = settings.points
    this.scripts = new Map()
    this.urls = new Map()
    this.pending = new Map()
    this.next = 0
    this.logSerial = 0
    this.epoch = 0
  }

  has (file, line) { return this.points.get(file)?.has(line) }
  bound (file, line) {
    const script = this.scripts.get(file)
    return !script?.lines && script?.bindings.get(line)?.point === this.point(file, line) && this.has(file, line)
  }

  point (file, line) { return this.points.get(file)?.get(line) }

  toggle (file, line) {
    this.setPoint(file, line, this.has(file, line) ? null : { kind: 'Breakpoint' })
  }

  setPoint (file, line, point) {
    const points = new Map(this.points.get(file))
    this.points.set(file, points)
    if (point) points.set(line, point)
    else points.delete(line)
    this.change((point?.kind || 'Removed') + ' ' + basename(file) + ':' + (line + 1))
    this.syncAll(file)
    if (!file.startsWith('remote:/')) {
      this.persist()
      this.onPoints?.()
    }
  }

  syncAll (file) {
    this.sync(file)
    for (const worker of this.workers.values()) worker.sync(file)
  }

  entries (only) {
    const rows = []
    for (const [file, points] of this.points) {
      if (only && file !== only) continue
      for (const [line, point] of points) rows.push({ file, line, point })
    }
    return rows.sort((a, b) => a.file.localeCompare(b.file) || a.line - b.line)
  }

  updatePoints (only, action) {
    const rows = this.entries(only)
    const affected = new Map()
    for (const { file, line, point } of rows) {
      if (!affected.has(file)) affected.set(file, new Map(this.points.get(file)))
      const next = affected.get(file)
      if (action === 'clear') next.delete(line)
      else if (action === 'reset') this.hits.delete(point)
      else {
        const updated = { ...point, disabled: action === 'disable' }
        this.hits.set(updated, this.count(point))
        next.set(line, updated)
      }
    }
    if (action !== 'reset') {
      for (const [file, points] of affected) {
        this.points.set(file, points)
        this.syncAll(file)
      }
      this.persist()
      this.onPoints?.()
    }
    this.change('Breakpoints ' + action + ' ' + rows.length)
  }

  count (point) { return (this.parent || this).hits.get(point) || 0 }

  // A V8 hit is already filtered by the source condition. Only suppress a
  // normal breakpoint stop when every reported ID is known and below limit.
  skipHit (params) {
    const root = this.parent || this
    const ids = new Set(params.hitBreakpoints)
    if (!ids.size) return false
    let stop = false
    for (const [file, script] of this.scripts) {
      for (const [line, { breakpointId, point }] of script.bindings) {
        if (!ids.delete(breakpointId)) continue
        const hits = this.count(point) + 1
        root.hits.set(point, hits)
        if (this.test) console.error('Hit', basename(file) + ':' + (line + 1), hits)
        if (hits >= (point.from || 1)) stop = true
      }
    }
    return !ids.size && !stop && params.reason === 'other'
  }

  persist () {
    if (this.settings.error) return this.change(this.settings.error)
    try { this.settings.save?.() } catch (error) { this.change('Debugger settings unsaved: ' + error.message) }
  }

  async cycleExceptions () {
    const state = exceptionModes[(exceptionModes.indexOf(this.settings.exceptions) + 1) % exceptionModes.length]
    this.settings.exceptions = state
    await Promise.all([this, ...this.workers.values()].filter(thread => thread.ws?.readyState === 1)
      .map(thread => thread.call('Debugger.setPauseOnExceptions', { state })))
    this.change('Exceptions ' + state)
    this.persist()
  }

  async setWatch (index, text) {
    const watches = this.settings.watches
    if (text && (!validExpression(text) || watches.some((item, i) => item === text && i !== index))) {
      return this.change('Invalid or duplicate watch')
    }
    if (text && index >= 16) return this.change('Maximum 16 watches')
    watches.splice(index, 1, ...(text ? [text] : []))
    this.change('Watches ' + watches.length)
    this.persist()
    await Promise.all([this, ...this.workers.values()].filter(thread => thread.pause?.frame)
      .map(thread => thread.frame(thread.pause.index, false)))
  }

  async readExpression (callFrameId, expression) {
    const { result, exceptionDetails } = await this.call('Debugger.evaluateOnCallFrame', {
      callFrameId, expression: '(' + expression + '\n)', silent: true,
      throwOnSideEffect: true, timeout: 1000
    })
    if (exceptionDetails) {
      const reason = exceptionDetails.exception?.description || exceptionDetails.text
      return { error: reason.split('\n')[0].slice(0, 140) }
    }
    return { result }
  }

  async inspect (callFrameId, expression) {
    const { result, error } = await this.readExpression(callFrameId, expression)
    if (error) return { error }
    const value = result.subtype === 'null' ? 'null' : result.type === 'string'
      ? JSON.stringify(result.value) : String(result.unserializableValue ?? result.description ?? result.value ?? result.type)
    return { value: value.slice(0, 200), id: result.subtype === 'proxy' ? undefined : result.objectId }
  }

  async evaluate (expression) {
    const { pause, epoch } = this
    const callFrameId = pause?.frame?.callFrameId
    if (!callFrameId) throw new Error('Select a paused project frame')
    const { value, id, error } = await this.inspect(callFrameId, expression)
    if (epoch !== this.epoch || pause !== this.pause) return
    if (error) return this.change('Evaluation failed ' + error)
    if (pause.evaluated) {
      this.collapse(pause.vars[0])
      pause.vars.shift()
    }
    pause.vars.unshift({ name: expression, value, id })
    pause.evaluated = true
    pause.selected = 0
    this.change('Result ' + value.slice(0, 140))
  }

  sync (file) {
    let script = this.scripts.get(file)
    if (!script && this.localImports && file.startsWith(this.project + sep)) {
      let lines = this.target.compiled?.get(file)
      if (!lines && /\.[cm]?js$/.test(file)) {
        const url = pathToFileURL(file).href
        lines = { get: lineNumber => ({ url, lineNumber, columnNumber: 0 }) }
      }
      if (lines) {
        script = { lines, bindings: new Map(), queue: Promise.resolve() }
        this.scripts.set(file, script)
      }
    }
    if (!script) return
    script.queue = script.queue.then(async () => {
      if (this.scripts.get(file) !== script) return
      for (const [line, { breakpointId, point }] of script.bindings) {
        if (this.point(file, line) === point) continue
        await this.call('Debugger.removeBreakpoint', { breakpointId })
        script.bindings.delete(line)
      }
      for (const [line, point] of this.points.get(file) ?? []) {
        if (point.disabled || script.bindings.has(line)) continue
        const location = script.lines ? script.lines.get(line) : script.sites.find(site => script.map(site)?.line === line)
        const where = basename(file) + ':' + (line + 1)
        if (!location) { this.change('No executable code at ' + where); continue }
        const options = {}
        let logId
        if (point.kind === 'Condition') options.condition = '(' + point.expression + '\n)'
        if (point.kind === 'Logpoint') {
          // V8 evaluates the condition in the hit frame. Always return false,
          // even for a truthy result, so logging alone never requests a stop.
          // Runtime.addBinding delivers a separate event for each visit.
          // Never infer hits from application output or introduce a pause.
          if (!this.logBinding) {
            this.logName = '__srvrCodeHit_' + randomUUID().replaceAll('-', '')
            this.logBinding = this.call('Runtime.addBinding', { name: this.logName })
          }
          await this.logBinding
          if (this.scripts.get(file) !== script) return
          logId = String(++this.logSerial)
          const label = JSON.stringify('[Logpoint ' + where + ']')
          options.condition = `(() => { try { globalThis.${this.logName}?.("${logId}") } catch {} try { console.log(${label}, (${point.expression}\n)) } catch (e) { console.error(${label}, e) } return false })()`
        }
        const { breakpointId } = script.lines
          ? await this.call('Debugger.setBreakpointByUrl', { ...location, ...options })
          : await this.call('Debugger.setBreakpoint', { location, ...options })
        if (this.scripts.get(file) !== script) return
        script.bindings.set(line, { breakpointId, point, logId })
        if (this.test) console.error('Inspector bound', where)
        this.change((script.lines ? 'Registered ' : 'Bound ') + where)
      }
    }).catch(error => { if (this.scripts.get(file) === script) this.change(error.message) })
  }

  call (method, params = {}) {
    return new Promise((resolve, reject) => {
      if (this.ws?.readyState !== 1) return reject(new Error('Debugger disconnected'))
      const id = ++this.next
      const timer = setTimeout(() => {
        this.pending.delete(id)
        reject(new Error(method + ' timed out'))
      }, 30000)
      this.pending.set(id, { resolve, reject, timer })
      this.ws.send(JSON.stringify({ id, method, params }))
    })
  }

  select (thread) {
    this.current = thread
    if (thread.pause?.frame) this.locate(thread.pause.frame)
    this.change('Thread ' + (thread.label || 'Main'))
  }

  cycle () {
    const threads = [this, ...this.workers.values()]
    this.select(threads[(threads.indexOf(this.current) + 1) % threads.length])
  }

  async prepareImports () {
    if (this.target.remoteRoot) return
    this.localImports = true
    for (const [file, points] of this.points) {
      if (!points.size) continue
      this.sync(file)
      await this.scripts.get(file)?.queue
    }
  }

  async attachWorker ({ sessionId, workerInfo, waitingForDebugger }) {
    // Each isolate owns a separate script ID space, request queue and scopes.
    const worker = new Debugger(status => {
      if (this.workers.get(sessionId) !== worker) return
      if (worker === this.current) this.change(status)
    }, frame => {
      if (this.workers.get(sessionId) !== worker) return
      this.current = worker
      this.locate(frame)
    })
    worker.parent = this
    worker.label = 'Worker ' + workerInfo.workerId
    worker.project = this.project
    worker.settings = this.settings
    worker.points = this.points
    worker.target = this.target
    worker.test = this.test
    worker.entrySteps = (this.target.output || this.target.solution) ? 4 : 0
    this.workers.set(sessionId, worker)
    worker.ws = {
      readyState: 1,
      send: message => {
        this.call('NodeWorker.sendMessageToWorker', { sessionId, message }).catch(err => {
          if (this.workers.get(sessionId) !== worker) return
          this.dropWorker(sessionId, err.message)
          this.call('NodeWorker.detach', { sessionId }).catch(() => {})
        })
      }
    }
    try {
      await worker.call('Debugger.enable')
      if (this.settings.exceptions !== 'none') await worker.call('Debugger.setPauseOnExceptions', { state: this.settings.exceptions })
      await worker.call('Debugger.setBlackboxPatterns', { patterns: ['^node:', '/node_modules/'] })
      await worker.prepareImports()
      if (waitingForDebugger) await worker.call('Runtime.runIfWaitingForDebugger')
      if (this.test) console.error('Attached', worker.label)
    } catch (error) {
      if (this.workers.get(sessionId) === worker) {
        this.dropWorker(sessionId, error.message)
        await this.call('NodeWorker.detach', { sessionId })
      }
    }
  }

  dropWorker (sessionId, reason) {
    const worker = this.workers.get(sessionId)
    if (!worker) return
    this.workers.delete(sessionId)
    worker.clear(reason)
    if (this.current === worker) this.select(this)
  }

  connect (project, { endpoint, origin, test, target }) {
    if (this.ws) return this.disconnect()
    this.hits = new WeakMap()
    this.test = test === true
    this.project = project
    this.origin = origin
    this.target = target
    if (target?.remoteRoot) {
      target.sources = new Map()
      target.sourceBytes = 0
    }
    this.entrySteps = (target?.output || target?.solution) ? 4 : 0
    // Load the optional client only when attaching. Older guest binaries
    // cannot use Undici's IP_TOS socket request.
    const WebSocket = createRequire(import.meta.url)('./ws/index.js')
    const ws = this.ws = new WebSocket(endpoint, { perMessageDeflate: false, handshakeTimeout: 15000 })
    this.change('Connecting debugger')
    ws.onclose = ws.onerror = event => {
      if (ws === this.ws) this.disconnect(event.message || 'Debug connection closed')
    }
    ws.onopen = async () => {
      try {
        await this.call('Debugger.enable')
        if (this.settings.exceptions !== 'none') await this.call('Debugger.setPauseOnExceptions', { state: this.settings.exceptions })
        if (target) {
          await this.call('NodeRuntime.notifyWhenWaitingForDisconnect', { enabled: true })
          await this.call('Debugger.setBlackboxPatterns', { patterns: ['^node:', '/node_modules/'] })
          await this.prepareImports()
          await this.call('NodeWorker.enable', { waitForDebuggerOnStart: true })
          this.change(target.remoteRoot ? 'Remote inspector connected' : 'Node inspector connected')
          await this.call('Runtime.runIfWaitingForDebugger')
          return
        }
        await this.call('Debugger.setBlackboxPatterns', { patterns: ['/node_modules/', '/@vite/', '/@react-refresh'] })
        const result = await this.call('Page.navigate', { url: origin + '/' })
        if (result.errorText) throw new Error(result.errorText)
        if (this.ws === ws) this.change('Debugger connected ' + basename(project))
      } catch (error) {
        if (this.ws === ws) this.disconnect(error.message)
      }
    }
    ws.onmessage = event => {
      if (ws !== this.ws) return
      this.message(JSON.parse(event.data)).catch(error => {
        if (ws === this.ws) this.change(error.message)
      })
    }
  }

  disconnect (message = 'Debugger disconnected') {
    const ws = this.ws
    if (!ws) return
    const target = this.target
    for (const worker of this.workers.values()) worker.clear(message)
    this.workers.clear()
    this.current = this
    for (const file of target?.sources?.keys() ?? []) this.points.delete(file)
    this.clear(message)
    if (ws.readyState === 1) {
      if (target) ws.send(JSON.stringify({ id: ++this.next, method: 'NodeWorker.disable' }))
      ws.send(JSON.stringify({ id: ++this.next, method: 'Debugger.disable' }))
    }
    ws.close()
    this.change(message)
    target?.disconnected?.(message)
  }

  clear (message) {
    this.logBinding = this.logName = undefined
    this.ws = null
    this.target = undefined
    this.localImports = false
    this.epoch++
    this.pause = null
    this.console = new DebugConsole(this)
    this.scripts.clear()
    this.urls.clear()
    this.loading.clear()
    for (const { reject, timer } of this.pending.values()) {
      clearTimeout(timer)
      reject(new Error(message))
    }
    this.pending.clear()
  }

  async parseScript (params) {
    let file = this.target
      ? nodeFile(this.target.remoteRoot || this.project, params.url, params.sourceMapURL, this.target.solution ? this.project : this.target.output)
      : projectFile(this.project, this.origin, params.url)
    if (!file) return
    const target = this.target
    if (target?.remoteRoot) {
      if (params.length > sourceLimit || target.sourceBytes >= 8 * sourceLimit) return
      let sources
      try { sources = await remoteMappings(target, file, params.sourceMapURL) } catch { sources = [] }
      if (this.target !== target) return
      if (!sources.length) {
        const { scriptSource } = await this.call('Debugger.getScriptSource', { scriptId: params.scriptId })
        if (this.target !== target) return
        sources = [{ path: file, text: scriptSource, map: sourceMapper(undefined, file) }]
      }
      const ready = this.call('Debugger.getPossibleBreakpoints', {
        start: { scriptId: params.scriptId, lineNumber: 0, columnNumber: 0 }
      })
      const locations = await ready
      if (this.target !== target) return
      for (const { path, text, map } of sources) {
        if (!text || text.includes('\0')) continue
        const size = Buffer.byteLength(text)
        if (size > sourceLimit || target.sourceBytes + size > 8 * sourceLimit) continue
        const name = path.slice(target.remoteRoot.length + 1)
        const local = this.project + sep + name
        let matches = false
        try {
          const info = statSync(local)
          matches = info.isFile() && info.size === size && realpathSync(local) === local &&
            readFileSync(local, 'utf8') === text
        } catch { /* No matching checkout required. */ }
        const key = matches ? local : 'remote:/' + name
        if (!matches) {
          target.sourceBytes += size
          target.sources.set(key, { name, text, project: this.project })
          if (this.test) console.error('Remote source', name, size)
        }
        await this.register(key, map, params.scriptId, locations)
      }
      return
    }
    try { if (realpathSync(file) !== file) return } catch { return }
    const map = sourceMapper(params.sourceMapURL, file)
    if (!map) return this.change('No source map for ' + basename(file))
    return this.register(file, map, params.scriptId)
  }

  async register (file, map, scriptId, known) {
    const prior = this.scripts.get(file)
    const script = prior?.lines ? prior : { bindings: new Map(), queue: Promise.resolve() }
    Object.assign(script, { scriptId, map, sites: [] })
    this.scripts.set(file, script)
    script.ready = known ? Promise.resolve(known) : this.call('Debugger.getPossibleBreakpoints', { start: { scriptId, lineNumber: 0, columnNumber: 0 } })
    const { locations } = await script.ready
    if (this.scripts.get(file) !== script) return
    delete script.lines
    script.sites = locations.map(({ lineNumber, columnNumber }) => ({ scriptId, lineNumber, columnNumber }))
    if (this.test) {
      const lines = new Set(script.sites.map(site => map(site)?.line).filter(Number.isInteger))
      console.error('Executable', basename(file), [...lines].map(line => line + 1).join(','))
    }
    this.change('Mapped ' + basename(file))
    this.sync(file)
  }

  async message ({ id, result, error, method, params }) {
    if (id) {
      const request = this.pending.get(id)
      if (!request) return
      clearTimeout(request.timer)
      this.pending.delete(id)
      if (error) request.reject(new Error(error.message))
      else request.resolve(result)
      return
    }
    if (method === 'Runtime.bindingCalled' && this.logName && params.name === this.logName) {
      const root = this.parent || this
      for (const [file, script] of this.scripts) {
        for (const [line, { point, logId }] of script.bindings) {
          if (!logId || logId !== params.payload) continue
          const count = this.count(point) + 1
          root.hits.set(point, count)
          if (this.test) console.error('Log hit', basename(file) + ':' + (line + 1), count)
          root.onLogHit?.()
          return
        }
      }
      return
    }
    if (method === 'NodeWorker.attachedToWorker') return this.attachWorker(params)
    if (method === 'NodeWorker.detachedFromWorker') return this.dropWorker(params.sessionId, 'Worker exited')
    if (method === 'NodeWorker.receivedMessageFromWorker') {
      return this.workers.get(params.sessionId)?.message(JSON.parse(params.message))
    }
    if (method === 'NodeRuntime.waitingForDisconnect' && this.target) {
      return this.disconnect('Node finished')
    }
    if (method === 'Debugger.scriptParsed') {
      if (params.url) this.urls.set(params.scriptId, params.url)
      const loading = this.parseScript(params)
      this.loading.add(loading)
      try { await loading } finally { this.loading.delete(loading) }
    }
    if (method === 'Debugger.resumed') {
      this.epoch++
      this.pause = null
      this.change('Debug running')
    }
    if (method === 'Debugger.paused') {
      // --inspect-brk can pause before the response to getPossibleBreakpoints.
      // Finish installing pre-launch points before enabling Continue.
      if (this.target) {
        const epoch = this.epoch
        await Promise.allSettled(this.loading)
        if (epoch !== this.epoch) return
        for (const script of this.scripts.values()) {
          await script.ready
          await script.queue
        }
        if (epoch !== this.epoch) return
      }
      if (this.skipHit(params)) return this.call('Debugger.resume')
      const frames = []
      const stack = []
      for (const frame of params.callFrames) {
        const row = { name: frame.functionName || '(anonymous)', file: frame.url || this.urls.get(frame.location.scriptId) || '(runtime)',
          pos: { line: frame.location.lineNumber, character: frame.location.columnNumber ?? 0 } }
        stack.push(row)
        for (const [file, script] of this.scripts) {
          if (!script.map || frame.location.scriptId !== script.scriptId) continue
          const pos = script.map(frame.location)
          if (pos) {
            Object.assign(row, { file, pos, index: frames.length })
            frames.push({ ...row, callFrameId: frame.callFrameId, scopes: frame.scopeChain })
            break
          }
        }
      }
      // TypeScript may emit an unmapped CommonJS prologue before the
      // first import. Step through it, stopping at the first real mapping.
      const exception = ['exception', 'promiseRejection'].includes(params.reason)
        ? String(params.data?.description ?? params.data?.unserializableValue ?? params.data?.value ?? params.data?.subtype ?? params.reason).split('\n')[0].slice(0, 160) || params.reason : undefined
      if (!exception && !frames.length && this.entrySteps && params.callFrames.length) {
        const entry = this.scripts.get(this.target.doc.path)
        if (entry && entry.scriptId === params.callFrames[0].location.scriptId) {
          this.entrySteps--
          return this.call('Debugger.stepOver')
        }
      }
      this.entrySteps = 0
      this.pause = { frames, stack, vars: [], index: 0, selected: 0, exception, data: params.data, reason: params.reason }
      if (!frames.length) {
        const root = this.parent || this
        root.current = this
        return this.change('Paused outside project. Ctrl R to resume')
      }
      await this.frame(0)
    }
  }

  async properties (objectId) {
    const { result } = await this.call('Runtime.getProperties', { objectId, ownProperties: true, generatePreview: false })
    return variables(result)
  }

  async frame (index, focus = true) {
    const epoch = ++this.epoch
    const pause = this.pause
    const frame = pause.frames[index]
    delete pause.console
    Object.assign(pause, { index, frame, vars: [], selected: 0, evaluated: false })
    if (focus) {
      if (!this.parent) this.current = this
      this.locate(frame)
    }
    const scopes = frame.scopes.map((scope, number) => ({ ...scope, number })).filter(s => ['local', 'block', 'catch', 'closure', 'module'].includes(s.type)).slice(0, 5)
    const [lists, watches] = await Promise.all([
      Promise.all(scopes.map(s => this.properties(s.object.objectId))),
      Promise.all(this.settings.watches.map(async name => {
        try {
          const item = await this.inspect(frame.callFrameId, name)
          return { name, watch: true, value: item.error ?? item.value, id: item.id }
        } catch (error) { return { name, watch: true, value: error.message } }
      }))
    ])
    if (epoch !== this.epoch) return
    pause.vars.push(...watches)
    const seen = new Set()
    for (const [i, list] of lists.entries()) for (const item of list) {
      if (seen.has(item.name)) continue
      seen.add(item.name)
      item.scope = scopes[i].type
      if (['local', 'closure', 'catch'].includes(item.scope) && /^[a-zA-Z_$][a-zA-Z0-9_$]*$/.test(item.name) && !['this', 'arguments'].includes(item.name)) {
        item.scopeNumber = scopes[i].number
        Object.assign(item, frame.edits?.get(item.name))
      }
      pause.vars.push(item)
    }
    if (pause.vars.length > watches.length) pause.selected = watches.length
    if (!focus && (this.parent || this).current !== this) return
    this.change('Paused ' + basename(frame.file) + ':' + (frame.pos.line + 1) +
      (pause.exception ? ' Exception ' + pause.exception : ''))
  }

  async editVariable (frame, item, text, expression = false) {
    const { pause, epoch } = this
    if (!pause || frame !== pause.frame || !pause.vars.includes(item) || (item.scopeNumber === undefined && !(item.parent && item.writable))) {
      throw new Error('Select an editable variable in the current frame')
    }
    let newValue
    if (expression) {
      const { result, error } = await this.readExpression(frame.callFrameId, text)
      if (epoch !== this.epoch || pause !== this.pause || !pause.vars.includes(item)) return
      if (error) throw new Error(error)
      if (result.type === 'function' || result.subtype === 'proxy') throw new Error('Choose a data value')
      newValue = result.objectId ? { objectId: result.objectId }
        : result.unserializableValue !== undefined ? { unserializableValue: result.unserializableValue }
          : result.type === 'undefined' ? {} : { value: result.value }
    } else newValue = variableValue(text)
    if (item.parent) return this.editProperty(item, newValue)

    await this.call('Debugger.setVariableValue', {
      callFrameId: frame.callFrameId, scopeNumber: item.scopeNumber, variableName: item.name, newValue
    })
    if (epoch !== this.epoch || pause !== this.pause) return
    // V8 can keep the original snapshot for a scope object after a write.
    // Read the binding in its actual frame and refresh dependent watches.
    const fresh = await this.inspect(frame.callFrameId, item.name)
    if (epoch !== this.epoch || pause !== this.pause) return
    if (fresh.error) throw new Error('Cannot verify change: ' + fresh.error)
    frame.edits ??= new Map()
    frame.edits.set(item.name, fresh)
    await this.frame(pause.index, false)
    if (this.pause !== pause || pause.frame !== frame || this.epoch !== epoch + 1) return
    const index = pause.vars.findIndex(row => row.name === item.name && row.scopeNumber === item.scopeNumber)
    if (index >= 0) pause.selected = index
    this.change('Variable ' + item.name + ' = ' + fresh.value)
  }

  async exceptionRows () {
    const { pause } = this
    if (!pause?.exception) throw new Error('No exception at this stop')
    const { data, reason } = pause
    const lines = [reason === 'promiseRejection' ? 'Promise rejection' : 'Exception']
    if (typeof data?.uncaught === 'boolean') lines.push(data.uncaught ? 'Uncaught' : 'Caught')
    const description = String(data?.description ?? data?.unserializableValue ?? data?.value ?? pause.exception)
    const [message, ...stack] = description.split('\n')
    const rows = [lines.join('   /   '), message]
    if (data?.objectId) {
      try {
        const fields = await this.properties(data.objectId)
        for (const field of fields.slice(0, 50)) {
          if (!['stack', 'message'].includes(field.name)) rows.push(field.name + '   ' + field.value)
        }
      } catch (error) { rows.push('Properties unavailable   ' + error.message) }
    }
    if (pause.frames.length) {
      rows.push('', 'PROJECT FRAMES')
      for (const frame of pause.frames) rows.push(frame.name + '   ' + frame.file + ':' + (frame.pos.line + 1) + ':' + (frame.pos.character + 1))
    }
    if (stack.length) rows.push('', 'RUNTIME STACK', ...stack.slice(0, 100))
    return rows
  }

  async editProperty (item, newValue) {
    const { pause, epoch } = this
    const path = []
    let root = item
    while (root.parent) {
      path.unshift(root.name)
      root = root.parent
    }
    const evaluated = pause.evaluated && root === pause.vars[0]
    // Pass keys and values as protocol arguments, including references to
    // existing objects. Recheck the descriptor immediately before writing.
    const { exceptionDetails, result } = await this.call('Runtime.callFunctionOn', {
      objectId: item.parent.id, silent: true, returnByValue: true,
      functionDeclaration: `function (key, value) {
        const descriptor = Object.getOwnPropertyDescriptor(this, key)
        if (!descriptor || !descriptor.writable) return false
        Object.defineProperty(this, key, { value })
        return true
      }`,
      arguments: [{ value: item.name }, newValue]
    })
    if (epoch !== this.epoch || pause !== this.pause) return
    if (exceptionDetails || result?.value !== true) throw new Error(exceptionDetails?.exception?.description || 'Property is no longer writable')
    // Drop stale aliases and recompute watches, then reopen the edited path.
    await this.frame(pause.index, false)
    const current = () => this.pause === pause && this.epoch === epoch + 1
    if (!current()) return
    if (evaluated) await this.evaluate(root.name)
    if (!current()) return
    let row = evaluated ? pause.vars[0] : pause.vars.find(v => v.name === root.name && v.watch === root.watch)
    for (const key of path) {
      if (!row?.id || !pause.vars.includes(row)) return this.change('Property updated. Path unavailable')
      pause.selected = pause.vars.indexOf(row)
      await this.expand(false)
      if (!current()) return
      row = pause.vars.find(v => v.parent === row && v.name === key)
    }
    if (!row) return this.change('Property updated. Path unavailable')
    pause.selected = pause.vars.indexOf(row)
    this.change('Property ' + row.name + ' = ' + row.value)
  }

  collapse (item) {
    const rows = this.pause.vars
    const start = rows.indexOf(item) + 1
    let end = start
    while ((rows[end]?.depth || 0) > (item.depth || 0)) end++
    rows.splice(start, end - start)
    item.children = false
  }

  async expand (notify = true) {
    const pause = this.pause
    const item = pause.vars[pause.selected]
    if (!item?.id) return
    if (item.children) {
      this.collapse(item)
    } else {
      const depth = (item.depth || 0) + 1
      if (depth > 8) return this.change('Property depth limit reached')
      const fields = await this.properties(item.id)
      if (this.pause !== pause || pause.vars[pause.selected] !== item || item.children) return
      const children = fields.slice(0, 40).map(field => ({ ...field, depth, parent: item }))
      item.children = children.length > 0
      pause.vars.splice(pause.selected + 1, 0, ...children)
      if (notify) return this.change('Properties ' + item.name + ' ' + children.length + ' of ' + fields.length)
    }
    if (notify) this.change('Collapsed ' + item.name)
  }
}

// Resolve only simple paths from the displayed frame. Completion never
// evaluates input or invokes a target getter.
export async function completions (thread, before) {
  const match = before.match(/(?:^|[\s(,+*/?:=!&|<>-])((?:[a-zA-Z_$][\w$]*(?:\.[a-zA-Z_$][\w$]*|\[\d+\])*\.)?)([a-zA-Z_$][\w$]*|)$/)
  if (!match) return
  const [, path, prefix] = match
  let rows = thread.pause.vars.filter(row => row.scope)
  if (path) {
    const keys = path.slice(0, -1).replace(/\[(\d+)\]/g, '.$1').split('.')
    if (keys.length > 8) return
    for (const key of keys) {
      const item = rows.find(row => row.name === key)
      if (!item?.id) return
      rows = await thread.properties(item.id)
    }
  }
  const names = rows.map(row => row.name).filter(name => /^[a-zA-Z_$][\w$]*$/.test(name) && name.startsWith(prefix))
  return { start: before.length - prefix.length, names: [...new Set(names)].sort().slice(0, 100) }
}

export class DebugConsole {
  constructor (thread) {
    this.thread = thread
    this.history = []
    this.entries = []
  }

  open () {
    const { pause } = this.thread
    if (!pause?.frame) return this.thread.change('Select a project frame')
    pause.console = { input: '', cursor: 0, index: this.history.length, scroll: 0, draft: '' }
    this.thread.change('Debug console ' + basename(pause.frame.file))
  }

  async key (usage, char, ctrl, shift) {
    const { thread, history, entries } = this
    const { pause, epoch } = thread
    const prompt = pause.console
    if (usage === 41) {
      delete pause.console
      return thread.change('Console closed')
    }
    if (prompt.busy) return
    const active = () => epoch === thread.epoch && pause.console === prompt && thread.pause === pause
    let { input, cursor } = prompt
    let status
    if (usage !== 43) delete prompt.menu
    prompt.notice = ''
    if (usage === 40) {
      const expression = input.trim()
      if (!expression) return thread.change()
      prompt.busy = true
      const { frame } = pause
      let result
      try {
        result = await thread.inspect(frame.callFrameId, expression)
      } catch (error) { result = { error: error.message } }
      if (!active()) return
      if (history.at(-1) !== expression) history.push(expression)
      if (history.length > 100) history.shift()
      const value = result.error ?? result.value
      entries.push({ expression, value, failed: !!result.error, file: basename(frame.file) + ':' + (frame.pos.line + 1) })
      if (entries.length > 100) entries.shift()
      Object.assign(prompt, { input: '', cursor: 0, index: history.length, scroll: 0, draft: '', busy: false })
      return thread.change(thread.test ? 'Console ' + (result.error ? 'error ' : 'result ') + value : 'Debug console')
    }
    if (usage === 43) {
      if (!prompt.menu) {
        prompt.busy = true
        let menu
        try { menu = await completions(thread, input.slice(0, cursor)) } catch (error) { prompt.notice = error.message }
        if (!active()) return
        prompt.busy = false
        if (!menu?.names.length) {
          prompt.notice ||= 'No matches'
          return thread.change('Console no matches')
        }
        prompt.menu = { ...menu, index: shift ? 0 : -1 }
      }
      const menu = prompt.menu
      menu.index = (menu.index + (shift ? -1 : 1) + menu.names.length) % menu.names.length
      const name = menu.names[menu.index]
      input = input.slice(0, menu.start) + name + input.slice(cursor)
      cursor = menu.start + name.length
      status = thread.test ? 'Console complete ' + name : 'Debug console'
    } else if (usage === 82 || usage === 81) {
      if (prompt.index === history.length) prompt.draft = input
      prompt.index = Math.max(0, Math.min(history.length, prompt.index + (usage === 82 ? -1 : 1)))
      input = history[prompt.index] ?? prompt.draft
      cursor = input.length
      status = 'Console history ' + prompt.index
    } else if (usage === 75 || usage === 78) {
      prompt.scroll = Math.max(0, Math.min(entries.length - 1, prompt.scroll + (usage === 75 ? 3 : -3)))
    } else if (ctrl && usage === 15) {
      entries.length = prompt.scroll = 0
      status = 'Console cleared'
    } else if (ctrl && usage === 24) {
      input = ''
      cursor = 0
    } else if (usage === 74) cursor = 0
    else if (usage === 77) cursor = input.length
    else if (usage === 80) cursor = Math.max(0, cursor - 1)
    else if (usage === 79) cursor = Math.min(input.length, cursor + 1)
    else if (usage === 42 && cursor) {
      input = input.slice(0, cursor - 1) + input.slice(cursor)
      cursor--
    } else if (usage === 76) input = input.slice(0, cursor) + input.slice(cursor + 1)
    else if (!ctrl && char) {
      input = input.slice(0, cursor) + char + input.slice(cursor)
      cursor += char.length
    }
    if (input.length <= 512) Object.assign(prompt, { input, cursor })
    else {
      delete prompt.menu
      prompt.notice = 'Expression limit 512 characters'
    }
    thread.change(status)
  }
}
