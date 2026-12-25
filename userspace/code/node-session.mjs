// The editor owns the debuggee. Only accept the loopback endpoint emitted
// by this child before any application code runs. Never forward its port.
import { spawn } from 'node:child_process'
import { once } from 'node:events'
import { existsSync, mkdtempSync, readFileSync, realpathSync, rmSync, readdirSync, renameSync, statSync, watch, writeFileSync } from 'node:fs'
import { basename, dirname, join, matchesGlob, relative, resolve, sep } from 'node:path'
import { createInterface } from 'node:readline'
import { pathToFileURL } from 'node:url'
import { nodeFile, sourceMapper } from './debug.mjs'
import { geometry } from './tools.mjs'

export function inspectorEndpoint (line) {
  return /^Debugger listening on (ws:\/\/127\.0\.0\.1:\d+\/[a-f0-9-]+)$/.exec(line)?.[1]
}

// A sibling package belongs to the same debug session only if the
// active package is a member of an enclosing npm workspace.
export function workspaceRoot (project) {
  for (let dir = dirname(project); dir !== dirname(dir); dir = dirname(dir)) {
    const manifest = join(dir, 'package.json')
    if (!existsSync(manifest)) continue
    const groups = JSON.parse(readFileSync(manifest, 'utf8')).workspaces
    const patterns = Array.isArray(groups) ? groups : groups?.packages
    const name = relative(dir, project)
    let member = false
    for (const pattern of patterns ?? []) {
      if (matchesGlob(name, pattern.replace(/^!/, '').replace(/^\.\//, '').replace(/\/$/, ''))) {
        member = !pattern.startsWith('!')
      }
    }
    if (member) return dir
  }
  return project
}

export function solutionConfig (project, workspace) {
  const manifest = join(project, 'package.json')
  if (!existsSync(manifest)) return
  const settings = JSON.parse(readFileSync(manifest, 'utf8')).srvrCode
  if (settings?.build === undefined) return
  if (settings.tsconfig) throw new Error('Choose either srvrCode.build or srvrCode.tsconfig')
  const file = realpathSync(resolve(project, settings.build))
  if (!file.startsWith(workspace + sep) || !file.endsWith('.json')) {
    throw new Error('Choose a solution inside the workspace')
  }
  return file
}

// Only opt into project builds explicitly. Frontend tsconfigs frequently
// contain references to projects unrelated to the requested server entry.
export function debugConfig (project) {
  const pkg = join(project, 'package.json')
  if (!existsSync(pkg)) return
  const name = JSON.parse(readFileSync(pkg, 'utf8')).srvrCode?.tsconfig
  if (name === undefined) return
  const file = realpathSync(resolve(project, name))
  if (!file.startsWith(project + sep) || !file.endsWith('.json')) {
    throw new Error('Choose a tsconfig inside this package')
  }
  return file
}

export function emittedEntry (project, path, output, emitted, compiled) {
  let entry
  for (const line of emitted) {
    const file = resolve(project, line)
    if (!file.startsWith(output + sep) || !/\.[cm]?js$/.test(file)) continue
    if (realpathSync(file) !== file) continue
    const text = readFileSync(file, 'utf8')
    const map = text.match(/\/\/# sourceMappingURL=(data:[^\s]+)\s*$/)?.[1]
    if (!map) continue
    const url = pathToFileURL(file).href
    const source = nodeFile(project, url, map, output)
    if (!source) continue
    if (source === path) entry = file
    if (!compiled && entry) return entry
    if (compiled) {
      // Seed breakpoints before synchronous imports run, then use V8's
      // actual executable positions once the script has loaded.
      const locate = sourceMapper(map, source)
      const lines = new Map()
      text.split('\n').forEach((line, lineNumber) => {
        const columnNumber = line.search(/\S/)
        if (columnNumber < 0) return
        const pos = locate({ lineNumber, columnNumber }) ?? locate({ lineNumber, columnNumber: line.length })
        if (pos && !lines.has(pos.line)) lines.set(pos.line, { url, lineNumber, columnNumber })
      })
      compiled.set(source, lines)
    }
  }
  if (entry) return entry
  throw new Error('Entry not emitted by the selected tsconfig')
}

// TypeScript reports only changed outputs in build mode. Retain the full
// set alongside the solution, including declarations and build info so a
// deleted output invalidates the index before the next incremental build.
export function solutionIndex (workspace, solution) {
  const dir = dirname(solution)
  const index = join(dir, '.srvr-code-' + basename(solution) + '.outputs')
  let files = []
  try {
    if (realpathSync(index) === index) {
      const saved = JSON.parse(readFileSync(index, 'utf8'))
      if (saved.version === 1 && saved.files.length && saved.files.every(file =>
        file.startsWith(workspace + sep) && realpathSync(file) === file && statSync(file).isFile())) {
        files = saved.files
      }
    }
  } catch { /* New checkout, incomplete or cleaned build. */ }
  return {
    files,
    save (outputs) {
      const temp = mkdtempSync(join(dir, '.srvr-code-index-'))
      try {
        const data = join(temp, 'outputs')
        writeFileSync(data, JSON.stringify({ version: 1, files: outputs }))
        renameSync(data, index)
      } finally { rmSync(temp, { recursive: true, force: true }) }
    }
  }
}

// Watch directories so atomic save/rename does not retire a file watch.
// Prune generated and dependency trees before allocating native watches.
export function watchSources (root, changed, fail) {
  const watchers = new Map()
  const skip = name => name.startsWith('.') || ['node_modules', 'dist', 'build', 'coverage'].includes(name)
  function add (dir) {
    if (watchers.has(dir)) return
    const listener = watch(dir, (event, name) => {
      if (!name || skip(name)) return
      const path = join(dir, name)
      if (event === 'rename') {
        if (watchers.has(path)) {
          for (const [key, handle] of watchers) {
            if (key === path || key.startsWith(path + sep)) {
              handle.close()
              watchers.delete(key)
            }
          }
          changed(path)
        }
        try {
          if (realpathSync(path) === path && statSync(path).isDirectory()) {
            add(path)
            return changed(path)
          }
        } catch (err) { if (err.code !== 'ENOENT') return fail(err) }
      }
      if (/\.(?:[cm]?[jt]sx?|json)$/.test(name)) changed(path)
    })
    watchers.set(dir, listener)
    listener.on('error', fail)
    for (const entry of readdirSync(dir, { withFileTypes: true })) {
      if (!entry.isDirectory() || skip(entry.name)) continue
      add(join(dir, entry.name))
    }
  }
  function close () {
    for (const listener of watchers.values()) listener.close()
    watchers.clear()
  }
  try { add(root) } catch (err) { close(); throw err }
  return close
}

export class NodeSession {
  constructor (ui, debug, doc, update, test) {
    this.ui = ui
    this.debug = debug
    this.doc = doc
    this.workspace = workspaceRoot(doc.project)
    this.update = update
    this.test = test
    this.kind = 'node'
    this.title = 'Node  ' + doc.base
    this.project = basename(doc.project)
    this.lines = []
    this.history = []
    this.scroll = 0
    this.running = true
  }

  page (up) {
    const { rows } = geometry(this.ui.width, this.ui.height)
    const offset = this.scroll + (up === null ? 0 : up ? rows : -rows)
    this.scroll = Math.max(0, Math.min(this.history.length - rows, offset))
    const end = this.history.length - this.scroll
    this.lines = this.history.slice(Math.max(0, end - rows), end)
    this.update(this)
  }

  log (line) {
    this.history.push(line.slice(0, 512))
    if (this.history.length > 500) this.history.shift()
    this.page(null)
    if (this.test) console.error('Node output', line.slice(0, 160))
  }

  stop () {
    this.stopped = true
    clearTimeout(this.debounce)
    this.closeWatch?.()
    this.wake?.()
    this.interrupt()
    return this.closed
  }

  interrupt () {
    if (this.debug.target === this) this.debug.disconnect()
    if (this.child && this.child.exitCode === null) this.child.kill('SIGKILL')
  }

  disconnected (message) {
    clearTimeout(this.timer)
    if (!this.stopped && message !== 'Node finished' && message !== 'Debugger disconnected') {
      this.log(message)
      this.stop()
    }
  }

  async execute (program, args, inspect = false) {
    const cwd = this.doc.project
    const child = this.child = spawn(program, args, {
      cwd, env: { ...process.env, PWD: cwd }, stdio: ['ignore', 'pipe', 'pipe']
    })
    const closed = once(child, 'close')
    if (inspect) {
      this.timer = setTimeout(() => {
        this.log('Timed out waiting for Node inspector')
        this.stop()
      }, 120000)
    }
    let attached = false
    createInterface({ input: child.stdout }).on('line', line => {
      if (!inspect && line.startsWith('TSFILE: ')) this.emitted.push(line.slice(8))
      else this.log(line)
    })
    createInterface({ input: child.stderr }).on('line', line => {
      const endpoint = inspect && !attached && inspectorEndpoint(line)
      if (!endpoint) return this.log(line)
      if (this.stopped || this.restart) return
      attached = true
      clearTimeout(this.timer)
      try {
        this.debug.connect(this.workspace, { endpoint, target: this, test: this.test })
      } catch (err) {
        this.log(err.message)
        this.stop()
      }
    })
    const [code, signal] = await closed
    this.child = undefined
    return signal || code
  }

  async run (watchMode = false) {
    this.watching = watchMode
    try {
      if (watchMode) {
        this.title = 'Watch  ' + this.doc.base
        const pending = new Set()
        this.closeWatch = watchSources(this.workspace, path => {
          if (this.stopped || this.outputs?.has(path)) return
          pending.add(path)
          clearTimeout(this.debounce)
          this.debounce = setTimeout(() => {
            const changes = [...pending].filter(file => !this.outputs?.has(file))
            const change = changes[0]
            pending.clear()
            if (this.stopped || !change) return
            if (this.ui.refresh?.(this.workspace, changes) === false) {
              this.log('Watch restart skipped. Resolve unsaved or missing files and restart with Ctrl K.')
              return
            }
            this.log('Changed ' + relative(this.workspace, change))
            this.restart = true
            if (!this.building) this.interrupt()
            this.wake?.()
          }, 350)
        }, err => {
          this.log(err.message)
          this.stop()
        })
      }
      do {
        this.restart = false
        this.result = undefined
        this.solution = this.output = this.compiled = undefined
        await this.launch()
        if (!watchMode || this.stopped) break
        if (this.restart) continue
        this.log('Watching ' + this.doc.base + ' after ' + this.result)
        this.result = 'Watching'
        this.update(this, 'Watching ' + this.doc.base)
        if (this.stopped) break
        await new Promise(resolve => { this.wake = resolve })
        this.wake = undefined
      } while (!this.stopped)
    } catch (err) {
      this.log(err.message)
      this.result = err.message
    } finally {
      this.closeWatch?.()
      clearTimeout(this.debounce)
      this.running = false
      if (this.stopped) this.result = 'Stopped'
      this.update(this, 'Node ' + this.doc.base + ' ' + this.result)
    }
  }

  async launch () {
    const { project, path, base } = this.doc
    let entry = path
    try {
      if (/\.[cm]?ts$/.test(path)) {
        const tool = 'node_modules/.bin/tsc'
        const tsc = [project, this.workspace, process.cwd()].map(dir => join(dir, tool)).find(existsSync)
        if (!tsc) throw new Error('Install TypeScript in the project or workspace')
        const solution = solutionConfig(project, this.workspace)
        const config = debugConfig(project)
        if (solution) this.solution = solution
        else this.output = mkdtempSync(join(project, '.srvr-code-'))
        this.emitted = []
        this.log(solution ? 'Building references for ' + base : 'Compiling ' + base + (config ? ' with ' + basename(config) : ''))
        const index = solution && solutionIndex(this.workspace, solution)
        this.building = true
        const code = await this.execute(tsc, solution ? [
          '--build', solution, ...(index.files.length ? [] : ['--force']), '--listEmittedFiles', '--sourceMap', 'false',
          '--inlineSourceMap', '--pretty', 'false'
        ] : config ? [
          '--project', config, '--outDir', this.output, '--noEmit', 'false',
          '--declaration', '--declarationDir', join(this.output, 'types'), '--emitDeclarationOnly', 'false',
          '--incremental', '--tsBuildInfoFile', join(this.output, 'build.tsbuildinfo'),
          '--sourceMap', 'false', '--inlineSourceMap', '--inlineSources', '--sourceRoot', '',
          '--listEmittedFiles', '--pretty', 'false'
        ] : ['--ignoreConfig', '--noCheck', '--target', 'es2022',
          '--module', 'nodenext', '--rewriteRelativeImportExtensions', '--inlineSourceMap',
          '--inlineSources', '--rootDir', project, '--outDir', this.output, path])
        this.building = false
        if (this.stopped) return
        const fresh = this.emitted.map(file => resolve(project, file))
        this.outputs = new Set([...(index?.files ?? []), ...fresh])
        if (code !== 0) throw new Error('TypeScript exit ' + code)
        if (solution) {
          this.compiled = new Map()
          const js = fresh.filter(file => /\.[cm]?js$/.test(file))
          this.log('Build emitted ' + js.length + ' JS' + js.map(file => ' ' + basename(file)).join(''))
        }
        entry = solution || config
          ? emittedEntry(this.workspace, path, this.output || this.workspace, this.outputs, this.compiled)
          : join(this.output, relative(project, path).replace(/ts$/, 'js'))
        if (solution && fresh.length) index.save([...this.outputs])
        if (this.restart) return
        if (!existsSync(entry)) throw new Error('Missing TypeScript output for ' + base)
      }
      this.log('Starting ' + base)
      const code = await this.execute(process.execPath, ['--inspect-brk=127.0.0.1:0', entry], true)
      this.result = this.stopped ? 'Stopped' : 'exit ' + code
    } catch (err) {
      this.result = err.message
      this.log(err.message)
    } finally {
      clearTimeout(this.timer)
      if (this.debug.target === this) this.debug.disconnect('Node finished')
      if (this.output) {
        try { rmSync(this.output, { recursive: true, force: true }) } catch (err) { this.log(err.message) }
      }
      this.building = false
    }
  }
}
