// The editor owns the debuggee. Only accept the loopback endpoint emitted
// by this child before any application code runs. Never forward its port.
import { spawn } from 'node:child_process'
import { once } from 'node:events'
import { existsSync, mkdtempSync, readFileSync, realpathSync, rmSync } from 'node:fs'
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
    if (this.debug.target === this) this.debug.disconnect()
    if (this.child && this.child.exitCode === null) this.child.kill('SIGKILL')
    return this.closed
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
      if (this.stopped) return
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

  async run () {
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
        // Preserve configured package entry points. Force emit so the
        // compiler lists even an unchanged entry on repeated launches.
        const code = await this.execute(tsc, solution ? [
          '--build', solution, '--force', '--listEmittedFiles', '--sourceMap', 'false',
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
        if (this.stopped) return
        if (code !== 0) throw new Error('TypeScript exit ' + code)
        if (solution) this.compiled = new Map()
        entry = solution || config
          ? emittedEntry(this.workspace, path, this.output || this.workspace, this.emitted.map(file => resolve(project, file)), this.compiled)
          : join(this.output, relative(project, path).replace(/ts$/, 'js'))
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
      this.running = false
      this.result ??= 'Stopped'
      this.update(this, 'Node ' + base + ' ' + this.result)
    }
  }
}
