// Keep locations from Chromium and the Node inspector zero-based
// until displaying them. No expression evaluation or property getter calls.
import { createRequire, SourceMap } from 'node:module'
import { fileURLToPath } from 'node:url'
import { basename, dirname, resolve, sep } from 'node:path'
import { realpathSync } from 'node:fs'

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
  if (output && file.startsWith(output + sep)) {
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

export function variables (descriptors) {
  return descriptors.filter(p => p.value && p.value.type !== 'function').map(({ name, value }) => ({
    name, value: String(value.unserializableValue ?? value.description ?? value.value ?? value.type).slice(0, 110),
    id: value.objectId
  }))
}

export class Debugger {
  constructor (change, locate) {
    this.change = change
    this.locate = locate
    this.points = new Map()
    this.scripts = new Map()
    this.pending = new Map()
    this.next = 0
    this.epoch = 0
  }

  has (file, line) { return this.points.get(file)?.has(line) }
  bound (file, line) { return this.scripts.get(file)?.bindings.has(line) }

  toggle (file, line) {
    if (!this.points.has(file)) this.points.set(file, new Set())
    const points = this.points.get(file)
    if (points.has(line)) points.delete(line)
    else points.add(line)
    this.change((points.has(line) ? 'Breakpoint ' : 'Removed ') + basename(file) + ':' + (line + 1))
    this.sync(file)
  }

  sync (file) {
    const script = this.scripts.get(file)
    if (!script) return
    script.queue = script.queue.then(async () => {
      if (this.scripts.get(file) !== script) return
      for (const [line, breakpointId] of script.bindings) {
        if (this.has(file, line)) continue
        await this.call('Debugger.removeBreakpoint', { breakpointId })
        script.bindings.delete(line)
      }
      for (const line of this.points.get(file) ?? []) {
        if (script.bindings.has(line)) continue
        const location = script.sites.find(site => script.map(site)?.line === line)
        const where = basename(file) + ':' + (line + 1)
        if (!location) { this.change('No executable code at ' + where); continue }
        const { breakpointId } = await this.call('Debugger.setBreakpoint', { location })
        if (this.scripts.get(file) !== script) return
        script.bindings.set(line, breakpointId)
        this.change('Bound ' + where)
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

  connect (project, { endpoint, origin, test, target }) {
    if (this.ws) return this.disconnect()
    this.test = test === true
    this.project = project
    this.origin = origin
    this.target = target
    this.entrySteps = target?.output ? 4 : 0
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
        if (target) {
          await this.call('NodeRuntime.notifyWhenWaitingForDisconnect', { enabled: true })
          await this.call('Debugger.setBlackboxPatterns', { patterns: ['^node:', '/node_modules/'] })
          this.change('Node inspector connected')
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
    this.ws = null
    const target = this.target
    this.target = undefined
    this.epoch++
    this.pause = null
    this.scripts.clear()
    for (const { reject, timer } of this.pending.values()) {
      clearTimeout(timer)
      reject(new Error(message))
    }
    this.pending.clear()
    if (ws.readyState === 1) ws.send(JSON.stringify({ id: ++this.next, method: 'Debugger.disable' }))
    ws.close()
    this.change(message)
    target?.disconnected(message)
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
    if (method === 'NodeRuntime.waitingForDisconnect' && this.target) {
      return this.disconnect('Node finished')
    }
    if (method === 'Debugger.scriptParsed') {
      const file = this.target
        ? nodeFile(this.project, params.url, params.sourceMapURL, this.target.output)
        : projectFile(this.project, this.origin, params.url)
      if (!file) return
      try { if (realpathSync(file) !== file) return } catch { return }
      const map = sourceMapper(params.sourceMapURL, file)
      if (!map) return this.change('No source map for ' + basename(file))
      const scriptId = params.scriptId
      const script = { scriptId, map, bindings: new Map(), queue: Promise.resolve(), sites: [] }
      this.scripts.set(file, script)
      script.ready = this.call('Debugger.getPossibleBreakpoints', { start: { scriptId, lineNumber: 0, columnNumber: 0 } })
      const { locations } = await script.ready
      if (this.scripts.get(file) !== script) return
      script.sites = locations.map(({ lineNumber, columnNumber }) => ({ scriptId, lineNumber, columnNumber }))
      if (this.test) {
        const lines = new Set(script.sites.map(site => map(site)?.line).filter(Number.isInteger))
        console.error('Executable', basename(file), [...lines].map(line => line + 1).join(','))
      }
      this.change('Mapped ' + basename(file))
      this.sync(file)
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
        for (const script of this.scripts.values()) {
          await script.ready
          await script.queue
        }
        if (epoch !== this.epoch) return
      }
      const frames = []
      for (const frame of params.callFrames) {
        for (const [file, script] of this.scripts) {
          if (frame.location.scriptId !== script.scriptId) continue
          const pos = script.map(frame.location)
          if (pos) frames.push({ file, pos, name: frame.functionName || '(anonymous)', scopes: frame.scopeChain })
        }
      }
      // TypeScript may emit an unmapped CommonJS prologue before the
      // first import. Step through it, stopping at the first real mapping.
      if (!frames.length && this.entrySteps && params.callFrames.length) {
        const entry = this.scripts.get(this.target.doc.path)
        if (entry && entry.scriptId === params.callFrames[0].location.scriptId) {
          this.entrySteps--
          return this.call('Debugger.stepOver')
        }
      }
      this.entrySteps = 0
      if (!frames.length) {
        this.pause = { frames, vars: [], index: 0 }
        return this.change('Paused outside project. Ctrl R to resume')
      }
      this.pause = { frames, vars: [], index: 0 }
      await this.frame(0)
    }
  }

  async properties (objectId) {
    const { result } = await this.call('Runtime.getProperties', { objectId, ownProperties: true, generatePreview: false })
    return variables(result)
  }

  async frame (index) {
    const epoch = ++this.epoch
    const pause = this.pause
    const frame = pause.frames[index]
    Object.assign(pause, { index, frame, vars: [], selected: 0 })
    this.locate(frame)
    const scopes = frame.scopes.filter(s => ['local', 'block', 'catch', 'closure', 'module'].includes(s.type)).slice(0, 5)
    const lists = await Promise.all(scopes.map(s => this.properties(s.object.objectId)))
    if (epoch !== this.epoch) return
    const seen = new Set()
    for (const list of lists) for (const item of list) {
      if (seen.has(item.name)) continue
      seen.add(item.name)
      pause.vars.push(item)
    }
    this.change('Paused ' + basename(frame.file) + ':' + (frame.pos.line + 1))
  }

  async expand () {
    const pause = this.pause
    const item = pause.vars[pause.selected]
    if (!item?.id) return
    if (item.children) {
      pause.vars.splice(pause.selected + 1, item.children)
      item.children = 0
    } else {
      const children = (await this.properties(item.id)).slice(0, 40)
      if (this.pause !== pause || pause.vars[pause.selected] !== item || item.children) return
      item.children = children.length
      pause.vars.splice(pause.selected + 1, 0, ...children.map(({ name, value }) => ({ name: '  ' + name, value })))
    }
    this.change()
  }
}
