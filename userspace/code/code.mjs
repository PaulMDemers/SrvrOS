import { Worker } from 'node:worker_threads'
import { spawn } from 'node:child_process'
import { once } from 'node:events'
import { existsSync, readFileSync, writeFileSync, renameSync, unlinkSync, statSync, realpathSync } from 'node:fs'
import { basename, dirname, extname, relative, join } from 'node:path'
import { createInterface } from 'node:readline'
import { pathToFileURL } from 'node:url'
import { Git, repository } from './git.mjs'
import { compare, mergedText } from './merge.mjs'
import { anchors, relocate, sourceText, subscriptions } from './external.mjs'
import { language } from './language.mjs'
import { terminal, scripts } from './tools.mjs'
import { NodeSession, workspaceRoot } from './node-session.mjs'
import { Debugger, debugSettings, movePoints } from './debug.mjs'
import { Project, search } from './project.mjs'
import { hit, view } from './view.mjs'

const webModes = { '.html': 'html', '.htm': 'html', '.css': 'css', '.json': 'json', '.jsonc': 'jsonc', '.vue': 'vue' }
async function web (doc, action, position) {
  const { default: service } = await import('./web.cjs')
  return service.webRequest(doc, action, position)
}

function projectRoot (file) {
  let dir = dirname(file)
  while (dir !== dirname(dir) && !existsSync(join(dir, 'package.json'))) dir = dirname(dir)
  return dir === dirname(dir) ? process.cwd() : dir
}

class Document {
  constructor (name, source) {
    if (source) {
      this.remote = true
      this.path = name
      this.project = source.project
      this.name = 'Read only  /  ' + source.name
      this.base = basename(name)
      this.saved = source.text
    } else {
      this.path = realpathSync(name)
      this.project = projectRoot(this.path)
      this.name = relative(process.cwd(), this.path)
      this.base = basename(this.path)
      this.folder = dirname(this.name)
      this.uri = pathToFileURL(this.path).href
      const info = statSync(this.path)
      if (!info.isFile() || info.size > 2 * 1024 * 1024) throw new Error('Choose a text file up to 2 MiB')
      this.web = /^(tsconfig|jsconfig)(\..*)?\.json$/.test(this.base) ? 'jsonc' : webModes[extname(this.path).toLowerCase()]
      this.language = this.web ?? ({ '.ts': 'typescript', '.tsx': 'typescriptreact', '.js': 'javascript', '.cjs': 'javascript', '.mjs': 'javascript', '.cts': 'typescript', '.mts': 'typescript', '.jsx': 'javascriptreact' })[extname(this.path)]
      this.saved = new TextDecoder('utf-8', { fatal: true, ignoreBOM: true }).decode(readFileSync(this.path))
      if (this.saved.includes('\0')) throw new Error('Binary file')
    }
    this.text = this.saved
    this.newline = this.text.includes('\r\n') ? '\r\n' : '\n'
    this.cursor = this.top = this.left = 0
    this.version = 1
    this.undo = []
    this.redo = []
    this.issues = []
    this.checked = false
  }

  get dirty () { return this.text !== this.saved }
  get id () { return { uri: this.uri } }

  position (at = this.cursor) {
    const before = this.text.slice(0, at)
    return { line: before.split('\n').length - 1, character: before.length - before.lastIndexOf('\n') - 1 }
  }

  // Keep the caret outside UTF-16 surrogate pairs and CRLF sequences.
  boundary (at, direction = -1) {
    if (at <= 0 || at >= this.text.length) return Math.max(0, Math.min(at, this.text.length))
    if (this.text.codePointAt(at - 1) > 0xffff || this.text.slice(at - 1, at + 1) === '\r\n') return at + direction
    return at
  }

  offset ({ line, character }) {
    const lines = this.text.split('\n')
    if (line >= lines.length) return this.text.length
    const start = lines.slice(0, line).join('\n').length + (line ? 1 : 0)
    return this.boundary(start + Math.min(character, lines[line].length))
  }

  replace (start, end, text, history = this.undo, cursor = start + text.length, reverse) {
    const before = debug.points.get(this.path)
    const after = reverse && reverse.after === before ? reverse.before : movePoints(before, this.text, start, end, text)
    if (before !== after) {
      if (!settings.unsaved.has(this.path)) settings.unsaved.set(this.path, before || new Map())
      debug.points.set(this.path, after || new Map())
    }
    history.push({ start, end: start + text.length, text: this.text.slice(start, end), cursor: this.cursor, before, after })
    if (history.length > 500) history.shift()
    this.text = this.text.slice(0, start) + text + this.text.slice(end)
    if (!this.dirty && settings.unsaved.delete(this.path)) {
      debug.syncAll(this.path)
      debug.persist()
    }
    this.cursor = cursor
    this.version++
    this.checked = false
    this.issues = []
  }

  save () {
    if (this.remote) throw new Error('Read-only remote source')
    if (sourceText(this.path) !== this.saved) throw new Error('File changed on disk. Save cancelled.')
    const temp = this.path + '.srvr-' + process.pid
    const stat = statSync(this.path)
    if (stat.nlink > 1) throw new Error('Cannot replace a hard-linked file')
    writeFileSync(temp, this.text, { flag: 'wx', mode: stat.mode & 0o777, flush: true })
    try {
      renameSync(temp, this.path)
    } catch (error) {
      unlinkSync(temp)
      throw error
    }
    this.saved = this.text
    this.external = null
    settings.capture(this.path, this.text)
    if (settings.unsaved.delete(this.path)) {
      debug.persist()
      if (trace) console.error('Relocated', this.base, [...debug.points.get(this.path).keys()].map(line => line + 1).join(','))
    }
  }
}

const silver = process.argv[2] === '--silver'
const workspace = silver ? JSON.parse(readFileSync(join(process.argv[3], 'code/workspace.json'), 'utf8')) : null
const trace = silver ? workspace.trace === true : process.argv[2] === '--trace'
const [root, ...files] = silver ? [process.argv[3], ...workspace.files] : process.argv.slice(trace ? 3 : 2)
if (!root || !files.length) throw new Error('Usage: node code.mjs WORKSPACE FILE.ts [FILE.tsx ...]')
process.chdir(root)
const docs = files.map(name => new Document(name))
const roots = [...new Set(docs.map(doc => {
  const workspace = workspaceRoot(doc.project)
  return workspace === process.cwd() ? doc.project : workspace
}))]
const project = new Project(roots)
const folders = project.entries.map(({ path }) =>
  ({ name: basename(path), uri: pathToFileURL(path).href }))
const ui = { docs, project, silver, compact: workspace?.compact, active: docs[0], online: false, status: 'Starting language servers...', popup: null, search: null }
const screen = silver ? { stdin: process.stdout, stdout: process.stdin } : spawn(import.meta.dirname + '/screen', [], { stdio: ['pipe', 'pipe', 'inherit'] })
const closed = silver ? [0] : once(screen, 'close')
const events = createInterface({ input: screen.stdout })
let painting = false
let changed = false
let stamp
let servers
let stopping = false
let confirmExit = false
let timer
let generation = 0

let nodeSession
const settings = debugSettings(join(import.meta.dirname, 'debug-state.json'), process.cwd(), roots)
if (settings.error) console.error(settings.error)
if (trace) console.error('Debug settings', settings.points.size, settings.watches.length, settings.exceptions)
const debug = ui.debug = new Debugger(status => {
  ui.debug = debug.current
  if (ui.expression && (ui.expression.doc !== ui.active ||
      (['Evaluate', 'Variable'].includes(ui.expression.kind) && ui.expression.frame !== debug.current.pause?.frame))) ui.expression = null
  if (!debug.ws) {
    for (const doc of docs.filter(d => d.remote)) docs.splice(docs.indexOf(doc), 1)
    if (ui.active.remote) ui.active = docs[0]
    if (ui.panel?.kind === 'sources') ui.panel = null
  }
  if (debug.current.pause) ui.panel = { kind: 'debug' }
  else if (ui.panel?.kind === 'debug') ui.panel = nodeSession?.running ? nodeSession : null
  paint(status)
}, frame => {
  const doc = openFile(frame.file)
  doc.cursor = doc.offset(frame.pos)
  activate(doc, 'Reading variables...')
}, settings)

const external = subscriptions(refreshFile, report)
function trackFiles () {
  external.update([...docs.map(d => d.path), ...[...settings.points].filter(([, rows]) => rows.size).map(([file]) => file)])
}
debug.onPoints = trackFiles
trackFiles()

function refreshFile (file, discard = false) {
  if (stopping) return
  const doc = docs.find(d => d.path === file && !d.remote)
  const points = settings.points.get(file)
  if (!doc && !points?.size) return
  let text
  try { text = sourceText(file) } catch {
    if (doc) doc.external = 'File missing or unreadable. Buffer retained. Ctrl Shift R retries.'
    paint('Unavailable ' + basename(file))
    return
  }
  if (doc && text === doc.saved && !discard) {
    if (doc.external) { doc.external = null; paint('File restored') }
    return
  }
  if (doc?.dirty && !discard && text !== doc.text) {
    doc.external = 'File changed on disk. Ctrl N to compare and merge. Ctrl Shift R to reload.'
    if (trace) console.error('External conflict', doc.base)
    paint('External conflict ' + doc.base)
    return
  }
  if (points) {
    if (doc?.dirty && text === doc.text) {
      settings.unsaved.delete(file)
      settings.capture(file, text)
    } else settings.reload(file, text, doc?.saved)
    debug.persist()
    if (trace) console.error('External points', basename(file), [...settings.points.get(file).keys()].map(n => n + 1).join(','))
  }
  if (!doc) return
  const position = doc.position()
  doc.external = null
  doc.saved = doc.text = text
  doc.newline = text.includes('\r\n') ? '\r\n' : '\n'
  doc.cursor = doc.offset(position)
  doc.undo = []
  doc.redo = []
  doc.version++
  doc.issues = []
  doc.checked = false
  if (doc === ui.active) {
    generation++
    ui.popup = ui.expression = null
  }
  changedDocument(doc)
  if (trace) console.error('Reloaded external', doc.base, doc.version)
  paint('Reloaded ' + doc.base)
}

// Reconcile notifications before the launcher's debounce expires. Never
// launch against a disk version that conflicts with the visible buffer.
ui.refresh = (workspace, changes) => {
  for (const file of changes) refreshFile(file)
  return !docs.some(doc => doc.path.startsWith(workspace + '/') && (doc.external || doc.dirty))
}

debug.onLogHit = () => { if (ui.breakpoints) paint() }

function paint (status) {
  if (status !== undefined) ui.status = status
  if (!ui.width || stopping) return
  if (painting) { changed = true; return }
  painting = true
  const doc = ui.active
  stamp = ['Code', doc.base, doc.version, ui.status, ...doc.issues.map(d => d.tag)].join(' ')
  if (trace && debug.test && ui.expression?.kind === 'Variable') stamp += ' Input length ' + ui.expression.text.length
  if (trace && debug.test && debug.current.pause?.frame && ui.status.startsWith('Paused ')) {
    const vars = debug.current.pause.vars.filter(v => !v.id).slice(0, 12)
    if (debug.current.label) stamp += ' ' + debug.current.label
    stamp += ' ' + vars.map(v => v.name + '=' + v.value.replace(/[\r\n]/g, ' ')).join(' ')
  }
  screen.stdin.write(view(ui))
}

function report (error) {
  console.error(error)
  paint(error.message)
}

let vite
let changingServer

async function stopVite () {
  debug.disconnect()
  const session = vite
  vite = null
  ui.dev = null
  if (session.child instanceof Worker) session.child.postMessage('stop')
  else session.child.stdin.end()
  const [code] = await session.closed
  if (code !== 0) throw new Error('Vite exited with status ' + code)
  paint('Vite stopped ' + session.name)
}

async function toggle (doc) {
  if (vite) return stopVite()
  paint('Starting Vite...')
  const host = trace ? '0.0.0.0' : '127.0.0.1'
  const child = ui.compact
    ? new Worker(new URL('./dev.mjs', import.meta.url), {
        workerData: { root: doc.project, host }, stdout: true, stderr: true
      })
    : spawn(process.execPath, [import.meta.dirname + '/dev.mjs', host],
      { cwd: doc.project, stdio: ['pipe', 'pipe', 'inherit'] })
  if (ui.compact) child.stderr.pipe(process.stderr, { end: false })
  const session = { child, project: doc.project, name: basename(doc.project),
    closed: once(child, ui.compact ? 'exit' : 'close') }
  const lines = createInterface({ input: child.stdout })
  const listening = new Promise(resolve => {
    lines.on('line', line => {
      if (line === 'SRVR_CODE_LISTENING') resolve(true)
      else if (trace) console.error(line)
    })
  })
  if (!await Promise.race([listening, session.closed.then(() => false)])) {
    throw new Error('Vite failed to start')
  }
  vite = session
  session.closed.then(() => {
    if (vite === session) {
      ui.dev = vite = null
      debug.disconnect()
      paint('Vite exited')
    }
  })
  ui.dev = session.name + ' :5173'
  paint('Vite ready ' + ui.dev)
}

function schedule () {
  clearTimeout(timer)
  if (!ui.online || stopping || !ui.active.language) return
  timer = setTimeout(() => check(ui.active).catch(report), 420)
}

async function check (doc) {
  const version = doc.version
  const issues = doc.web
    ? (await web(doc, 'diagnostic')).map(d => ({ ...d, tag: doc.web.toUpperCase() + (d.code ? ' ' + d.code : '') }))
    : (await Promise.all(servers.map(s => s.request('textDocument/diagnostic', { textDocument: doc.id }))))
        .flatMap(({ items }, index) => items.map(d => ({
          ...d, index, tag: (index ? 'Oxlint ' : 'TS') + d.code
        })))
  if (version !== doc.version || stopping || !docs.includes(doc)) return
  doc.issues = issues
  doc.checked = true
  if (doc === ui.active && !ui.panel && !ui.git && !ui.review && !project.focus && !ui.popup && ui.search === null) paint('Checked')
}

async function start () {
  const programs = ui.compact ? ['tsc'] : ['tsc', 'oxlint']
  const results = await Promise.allSettled(programs.map(name => language(name, folders, schedule)))
  const failed = results.find(r => r.status === 'rejected')
  servers = results.filter(r => r.status === 'fulfilled').map(r => r.value)
  if (failed) {
    await Promise.allSettled(servers.map(s => s.close()))
    servers = []
    throw failed.reason
  }
  for (const doc of docs) opened(doc)
  ui.online = true
  paint('Language servers ready')
  schedule()
}

function opened (doc) {
  if (!doc.language || doc.web) return
  for (const server of servers) server.notify('didOpen', { textDocument: {
    ...doc.id, version: doc.version, languageId: doc.language, text: doc.text
  } })
}

function activate (doc, status = 'Switched') {
  ui.review = null
  ui.panel = null
  ui.active = doc
  ui.search = ui.popup = null
  project.focus = false
  schedule()
  paint(status)
}

function browse (usage) {
  const file = project.navigate(usage)
  if (!file) return paint('Browse ' + project.current.name)
  const doc = openFile(file)
  activate(doc, 'Opened ' + doc.name)
}

function openFile (file) {
  let doc = docs.find(d => d.path === file)
  if (!doc) {
    doc = new Document(file, debug.target?.sources?.get(file))
    if (doc.path !== file) throw new Error('Path changed. Refresh the folder.')
    if (ui.online) opened(doc)
    docs.push(doc)
    trackFiles()
  }
  return doc
}

function closeTab (doc) {
  if (doc.dirty) return paint('Save or undo changes before closing this tab')
  if (!doc.remote && docs.filter(d => !d.remote).length === 1) return paint('Use Ctrl Q to close the last tab')
  if (ui.online && doc.language && !doc.web) for (const server of servers) server.notify('didClose', { textDocument: doc.id })
  const index = docs.indexOf(doc)
  docs.splice(index, 1)
  trackFiles()
  activate(doc === ui.active ? docs[Math.min(index, docs.length - 1)] : ui.active, 'Closed ' + doc.base)
}

function edit (doc, start, end, text, direction) {
  if (doc.remote) return paint('Read-only remote source')
  if (direction) {
    const change = doc[direction].pop()
    if (!change) return
    doc.replace(change.start, change.end, change.text, doc[direction === 'undo' ? 'redo' : 'undo'], change.cursor, change)
  } else {
    doc.redo.length = 0
    doc.replace(start, end, text)
  }
  changedDocument(doc)
  if (!doc.dirty && doc.external) refreshFile(doc.path)
  paint(!doc.language ? 'Edited' : ui.online ? 'Checking...' : 'Starting...')
}

function changedDocument (doc) {
  if (ui.online && doc.language) {
    if (!doc.web) for (const server of servers) server.notify('didChange', {
      textDocument: { ...doc.id, version: doc.version }, contentChanges: [{ text: doc.text }]
    })
    schedule()
  }
}

async function command (doc, action) {
  const current = generation
  const params = { textDocument: doc.id, position: doc.position() }
  if (!doc.language) return paint('Text file')
  if (!ui.online) return paint('Servers are starting')
  if (action === 'fix') {
    const lint = doc.issues.filter(d => d.index === 1)
    const issue = lint.find(d => d.range.start.line === params.position.line) ?? lint[0]
    if (!issue) return paint('No lint issue')
    const actions = await servers[1].request('textDocument/codeAction', {
      textDocument: doc.id, range: issue.range, context: { diagnostics: [issue], only: ['quickfix'] }
    })
    if (generation !== current) return
    const edits = actions?.find(a => a.kind === 'quickfix')?.edit?.changes?.[doc.uri]
    if (edits?.length !== 1) return paint('No single-edit fix available')
    const [{ range, newText }] = edits
    edit(doc, doc.offset(range.start), doc.offset(range.end), newText)
    return paint('Quick fix applied')
  }
  const result = doc.web ? await web(doc, action, params.position)
    : await servers[0].request('textDocument/' + action, params)
  if (generation !== current) return
  if (action === 'hover') {
    const content = result?.contents?.value ?? result?.contents
    const label = doc.web ? content?.replace(/!\[[^\]]*\]\([^)]+\)/g, '').replaceAll('&nbsp;', ' ').replace(/\s+/g, ' ').slice(0, 220) : content
    if (!label) return paint('No type information')
    ui.popup = { items: [{ label: String(label) }], index: -1 }
    return paint('Hover ' + label)
  }
  const prefix = /[\w$]*$/.exec(doc.text.slice(0, doc.cursor))[0]
  const items = doc.web ? result.items : (result?.items ?? result ?? []).filter(i => i.label.startsWith(prefix)).slice(0, 6)
  if (!items.length) return paint('No completions')
  ui.popup = { items, index: 0, prefix }
  paint('Complete ' + items.map(i => i.label).join(' '))
}

function find (doc, next) {
  const query = ui.search
  const at = doc.text.indexOf(query, doc.cursor + (next ? 1 : 0))
  const match = at < 0 ? doc.text.indexOf(query) : at
  if (match >= 0) doc.cursor = match
  paint(match >= 0 ? 'Found ' + query : 'No match')
}

let shell, task
let searchTimer

function panelUpdate (panel, status) {
  if (stopping) return
  if (trace && panel.kind === 'shell' && panel.lines.length) {
    // Only trace readiness and version output, never shell commands or history.
    if (!panel.prompt && panel.lines.some(line => line.endsWith(' $'))) {
      panel.prompt = true
      console.error('Terminal prompt ' + panel.project)
    }
    const version = panel.lines.find(line => /^v\d+\.\d+\.\d+$/.test(line))
    if (version && !panel.version) {
      panel.version = version
      console.error('Terminal Node ' + version)
    }
  }
  if (ui.panel === panel) paint(status)
  else if (status) paint(status)
}

function showPanel (panel, message) {
  clearTimeout(searchTimer)
  ui.popup = ui.search = null
  project.focus = false
  ui.panel = panel
  paint(message)
}

function queryProjects (panel) {
  const query = panel.query
  clearTimeout(searchTimer)
  panel.index = 0
  panel.items = []
  panel.info = query ? 'Searching...' : 'Type to search all projects'
  paint(panel.info)
  if (!query) return
  const cancelled = () => stopping || panel !== ui.panel || panel.query !== query
  search(roots, docs, query, cancelled).then(({ matches, skipped, capped }) => {
    if (cancelled()) return
    panel.items = matches
    panel.info = matches.length + (capped ? '+' : '') + ' matches' + (skipped ? '    ' + skipped + ' skipped' : '')
    paint('Search ' + query + ' ' + panel.info)
  }).catch(error => {
    if (!cancelled()) { panel.info = error.message; report(error) }
  })
}

function selectItem (panel) {
  const item = panel.items[panel.index]
  if (!item) return
  if (panel.kind === 'sources') return activate(openFile(item.file), 'Loaded ' + item.name)
  if (panel.kind === 'scripts') {
    if (task?.running) return showPanel(task, 'A script is running')
    task = terminal(ui, panel.cwd, item.name, panelUpdate)
    return showPanel(task, 'Running ' + task.title + ' ' + task.project)
  }
  const doc = openFile(item.file)
  if (!doc.text.startsWith(panel.query, item.at)) return queryProjects(panel)
  doc.cursor = item.at
  activate(doc, 'Match ' + item.name + ':' + item.line + ':' + item.column)
}

function panelKey (panel, usage, code, modifiers, char) {
  if (!panel.items) {
    if (panel.kind === 'node') {
      if (usage === 41) return showPanel(null, 'Ready')
      if (usage === 75 || usage === 78) panel.page(usage === 75)
      return
    }
    if (usage === 41 && !panel.running) return showPanel(null, 'Ready')
    if ((modifiers & 0x22) && (usage === 75 || usage === 78)) panel.page(usage === 75)
    else panel.send(usage, code, modifiers)
    return
  }
  if (usage === 41) return showPanel(null, 'Ready')
  if (usage === 40) return selectItem(panel)
  if (usage === 81 || usage === 82) {
    const count = panel.items.length
    if (count) panel.index = (panel.index + (usage === 81 ? 1 : -1) + count) % count
    return paint()
  }
  if (panel.kind === 'search' && (usage === 42 || char)) {
    panel.query = usage === 42 ? panel.query.slice(0, -1) : panel.query + char
    panel.items = []
    panel.info = 'Searching...'
    clearTimeout(searchTimer)
    searchTimer = setTimeout(() => queryProjects(panel), 200)
    paint()
  }
}

function expressionKey (input, usage, char, ctrl) {
  if (usage === 41) { ui.expression = null; return paint('Cancelled') }
  if (usage === 40) {
    const expression = input.text.trim()
    if (!expression) return
    ui.expression = null
    if (input.kind === 'Variable') {
      return debug.current.editVariable(input.frame, input.item, expression, input.expression).catch(error => paint('Edit failed ' + error.message))
    }
    if (input.kind === 'Watch') return debug.setWatch(input.index, expression).catch(report)
    if (input.kind === 'Evaluate') {
      if (input.frame !== debug.current.pause?.frame) return paint('Frame changed')
      return debug.current.evaluate(expression).catch(report)
    }
    const file = input.file || input.doc.path
    const prior = debug.point(file, input.line)
    const point = { kind: input.kind, expression }
    if (prior?.disabled) point.disabled = true
    if (prior?.from && input.kind !== 'Logpoint') point.from = prior.from
    return debug.setPoint(file, input.line, point)
  }
  if (input.kind === 'Watch' && (usage === 81 || usage === 82)) {
    const size = settings.watches.length + 1
    input.index = (input.index + (usage === 81 ? 1 : -1) + size) % size
    input.text = settings.watches[input.index] || ''
  } else if (input.kind === 'Watch' && usage === 76 && input.index < settings.watches.length) {
    ui.expression = null
    return debug.setWatch(input.index, '').catch(report)
  } else if (usage === 43 && input.kind === 'Variable') {
    input.expression = !input.expression
    return paint(input.expression ? 'Expression mode' : 'Literal mode')
  } else if (usage === 43) {
    if (input.kind === 'Evaluate') input.kind = 'Watch'
    else if (input.kind === 'Watch') {
      if (input.frame) input.kind = 'Evaluate'
    } else input.kind = input.kind === 'Condition' ? 'Logpoint' : 'Condition'
  }
  else if (ctrl && usage === 24) input.text = ''
  else if (usage === 42) input.text = input.text.slice(0, -1)
  else if (!ctrl && char && input.text.length < 512) input.text += char
  paint()
}

function inspectKey (state, usage) {
  const menu = state.details
  if (usage === 41) {
    delete state.details
    return paint('Inspection closed')
  }
  if (usage === 43 && !menu.lines) {
    const prior = menu.rows[menu.index]?.index ?? state.index
    menu.full = !menu.full
    menu.rows = menu.full ? state.stack : state.frames
    menu.index = Math.max(0, menu.rows.findIndex(row => row.index === prior))
    return paint((menu.full ? 'Runtime stack ' : 'Project stack ') + menu.rows.length)
  }
  const rows = menu.lines || menu.rows
  const step = Math.max(1, Math.floor((ui.height - 200) / 25))
  const delta = { 82: -1, 81: 1, 75: -step, 78: step, 74: -Infinity, 77: Infinity }[usage]
  if (delta) menu.index = Math.max(0, Math.min(rows.length - 1, menu.index + delta))
  if (usage === 80 || usage === 79) menu.offset = Math.max(0, menu.offset + (usage === 79 ? 8 : -8))
  if (usage === 40 && !menu.lines) {
    const index = rows[menu.index]?.index
    if (index === undefined) return paint('Runtime frame has no project source')
    delete state.details
    return debug.current.frame(index).catch(report)
  }
  paint()
}

async function showException (thread) {
  const state = thread.pause
  const lines = await thread.exceptionRows()
  if (thread !== debug.current || state !== thread.pause) return
  state.details = { lines, index: 0, offset: 0 }
  paint('Inspect ' + lines[0] + ' ' + lines[1])
}

function managePoints (usage, char, ctrl) {
  const menu = ui.breakpoints
  const items = debug.entries(menu.file)
  const item = items[menu.index]
  if (usage === 41 || (ctrl && usage === 16)) {
    ui.breakpoints = null
    return paint('Ready')
  }
  if (menu.confirm) {
    if (usage === 40) {
      menu.index = 0
      menu.confirm = false
      debug.updatePoints(menu.file, 'clear')
    }
    return
  }
  if (usage === 9 && menu.digits === undefined) {
    menu.file = menu.file ? undefined : ui.active.path
    menu.index = 0
    return paint('Breakpoints ' + (menu.file ? 'file ' : 'all ') + debug.entries(menu.file).length)
  }
  if (!item) return
  const { file, line, point } = item
  if (menu.digits !== undefined) {
    if (usage === 42) menu.digits = menu.digits.slice(0, -1)
    else if (/^\d$/.test(char) && menu.digits.length < 8) menu.digits += char
    else if (usage === 40) {
      const from = Number(menu.digits) || 1
      delete menu.digits
      debug.setPoint(file, line, { ...point, from })
      return paint('Break from hit ' + from)
    }
    return paint()
  }
  if (usage === 6) {
    menu.confirm = true
    return paint('Confirm clear ' + items.length)
  }
  if ([7, 8, 23].includes(usage)) return debug.updatePoints(menu.file, { 7: 'disable', 8: 'enable', 23: 'reset' }[usage])
  if (usage === 12) {
    ui.breakpoints = null
    ui.expression = { doc: ui.active, file, line, kind: point.expression ? point.kind : 'Condition', text: point.expression || '' }
    return paint('Edit breakpoint ' + basename(file) + ':' + (line + 1))
  }
  if (usage === 81 || usage === 82) menu.index = (menu.index + items.length + (usage === 81 ? 1 : -1)) % items.length
  else if (usage === 40) {
    const doc = openFile(file)
    doc.cursor = doc.offset({ line, character: 0 })
    ui.breakpoints = null
    const status = 'Breakpoint ' + doc.base + ':' + (line + 1)
    if (!debug.current.pause) return activate(doc, status)
    ui.active = doc
    return paint(status)
  } else if (usage === 44) {
    debug.setPoint(file, line, { ...point, disabled: !point.disabled })
    return paint((point.disabled ? 'Enabled ' : 'Disabled ') + basename(file) + ':' + (line + 1))
  } else if (usage === 76) {
    menu.index = Math.max(0, Math.min(menu.index, items.length - 2))
    return debug.setPoint(file, line, null)
  } else if (usage === 11 && point.kind !== 'Logpoint') menu.digits = ''
  else if (usage === 21) {
    debug.hits.delete(point)
    return paint('Reset hits ' + basename(file) + ':' + (line + 1))
  }
  paint()
}

function checkGitBuffers (client, path) {
  if (docs.some(doc => !doc.remote && (path ? doc.path === path : doc.path.startsWith(client.root + '/')) &&
    (doc.dirty || doc.external))) throw new Error('Save or reload affected files first')
}

// History previews never replace the active document or its undo stack.
async function historyKey (panel, usage, char) {
  const { client, menu } = panel
  const entry = menu.entries[menu.index]
  if (menu.lines) {
    const rows = Math.max(1, Math.floor((ui.height - 242) / 23))
    const step = { 81: 1, 82: -1, 75: -rows, 78: rows, 74: -Infinity, 77: Infinity }[usage] || 0
    menu.top = Math.max(0, Math.min(menu.lines.length - rows, menu.top + step))
    if (usage === 79 || usage === 80) menu.offset = Math.max(0, menu.offset + (usage === 79 ? 8 : -8))
    return
  }
  if (menu.kind === 'graph' && !menu.pending && usage !== 40 && entry) {
    if (usage === 12) {
      panel.menu = { rebase: await client.rebasePlan(entry.id) }
      return 'Git rebase plan ' + panel.menu.rebase.rows.length
    }
    const action = { 6: 'cherry-pick', 21: 'revert', 4: 'amend' }[usage]
    if (action) {
      menu.review = await client.reviewState()
      if (menu.review.operation) throw new Error('Complete or abort the current operation first')
      if (action === 'amend' && menu.review.head !== entry.id) throw new Error('Select HEAD to amend')
      menu.pending = action
      menu.note = ''
      return 'Git confirm ' + action + ' ' + entry.subject
    }
  }
  if (menu.pending) {
    if (usage !== 40) return
    if (menu.pending !== 'drop') checkGitBuffers(client)
    panel.menu = null
    if (menu.kind === 'graph') {
      const result = await client.replay(menu.review, menu.pending, entry, menu.note)
      return 'Git ' + result
    }
    const result = await client.stash(menu.pending, entry, menu.note)
    return 'Git stash ' + result
  }
  if (usage === 81 || usage === 82) {
    menu.index = Math.max(0, Math.min(menu.entries.length - 1, menu.index + (usage === 81 ? 1 : -1)))
    if (menu.kind === 'graph') return 'Git selected ' + menu.entries[menu.index].subject
  } else if ((usage === 75 && menu.page) || (usage === 78 && menu.more)) {
    panel.menu = await client.history(menu.kind, menu.file, menu.page + (usage === 78 ? 1 : -1), menu.anchor)
  } else if (usage === 40 && entry) {
    const patch = await client.historyPatch(menu, entry)
    menu.lines = patch.split('\n')
    menu.top = menu.offset = 0
    return 'Git patch ' + menu.kind + ' ' + entry.id.slice(0, 8)
  } else if (menu.kind === 'stash') {
    const action = { 17: 'save', 4: 'apply', 19: 'pop', 76: 'drop' }[usage]
    if (!action || (!entry && action !== 'save')) return
    menu.pending = action
    menu.note = ''
    return 'Git confirm stash ' + action
  }
}

function editRebase (plan, usage) {
  const { rows, index } = plan
  const direction = [82, 14].includes(usage) ? -1 : 1
  const next = Math.max(0, Math.min(rows.length - 1, index + direction))
  if (usage === 13 || usage === 14) {
    const row = rows[index]
    rows[index] = rows[next]
    rows[next] = row
    plan.index = next
  } else if (usage === 81 || usage === 82) plan.index = next
  else if (usage === 40) plan.confirm = true
  else {
    const action = { 19: 'pick', 22: 'squash', 7: 'drop' }[usage]
    if (action) rows[index].action = action
  }
  return plan.confirm ? 'Git confirm rebase' : 'Git plan ' + rows[plan.index].action + ' ' + rows[plan.index].subject
}

async function gitOperation (panel, usage, item, path, char) {
  const { client, menu } = panel
  const action = { 9: 'fetch', 15: 'pull', 19: 'push', 18: 'publish', 14: 'authenticate' }[usage]
  if (!menu) {
    if (usage === 10) {
      panel.menu = await client.graph()
      if (trace && existsSync(join(import.meta.dirname, 'node-test'))) console.error('Git graph rows', JSON.stringify(panel.menu.entries.map(row => [row.subject, row.refs])))
      return 'Git graph ' + panel.menu.entries.length
    }
    if (panel.operation && [4, 27, 29].includes(usage)) {
      const step = { 4: 'abort', 27: 'continue', 29: 'skip' }[usage]
      const review = await client.reviewState()
      if (review.operation !== panel.operation) throw new Error('Operation changed. Refresh first')
      panel.menu = { step, review }
      return 'Git confirm ' + step
    }
    if (usage === 27 || usage === 29) return
    const kind = { 23: 'stash', 25: 'commits', 28: 'file' }[usage]
    if (kind) {
      panel.menu = await client.history(kind, kind === 'file' ? relative(client.root, ui.active.path) : undefined)
      return 'Git history ' + kind + ' ' + panel.menu.entries.length
    }
    if (usage === 4) {
      panel.menu = { merge: await client.mergePreview(null) }
      return 'Git confirm abort'
    }
    if (usage === 5) {
      const { names, current } = await client.branches()
      panel.menu = { names, current, index: Math.max(0, names.indexOf(current)) }
      return 'Git branches ' + current
    }
    if (usage === 11 || usage === 13) {
      if (!item) throw new Error('Select a modified file')
      const plan = await client.hunks(item, usage === 13)
      panel.menu = { plan, index: 0, offset: 0, top: 0 }
      return 'Git hunks ' + plan.hunks.length
    }
    const target = await client.destination()
    const cols = Math.floor((ui.width - 54) / 10)
    if (target.branch.length + 20 > cols || Math.ceil(target.url.length / cols) * 23 > ui.height - 278) {
      throw new Error('Enlarge the window to review the remote')
    }
    panel.menu = { target, action }
    return 'Git confirm ' + action
  }
  let result
  if (menu.step || menu.rebase) {
    checkGitBuffers(client)
    panel.menu = null
    result = 'Git ' + (menu.step ? await client.replay(menu.review, menu.step) : await client.rebase(menu.rebase))
  } else if (menu.entries) {
    result = await historyKey(panel, usage, char)
    if (panel.menu) return result
  } else if (menu.merge) {
    if (usage !== 40) return
    checkGitBuffers(client)
    panel.menu = null
    result = 'Git merge ' + await client.applyMerge(menu.merge)
  } else if (menu.plan) {
    const { plan, index } = menu
    if (usage !== 40) return
    if (!plan.staged) checkGitBuffers(client, path)
    await client.applyHunk(plan, index)
    result = 'Git hunk ' + (plan.staged ? 'unstaged ' : 'staged ') + (index + 1)
  } else if (menu.target) {
    if (usage !== 40) return
    if (menu.action === 'pull') checkGitBuffers(client)
    panel.menu = null
    await client.remote(menu.action, menu.target)
    result = menu.action === 'authenticate' ? 'Git credential ' + (client.authUrl ? 'enabled' : 'disabled')
      : 'Git ' + menu.action + ' origin/' + menu.target.branch
  } else {
    if (usage === 17) {
      menu.name = ''
      return 'Git new branch'
    }
    const name = menu.name ?? menu.names[menu.index]
    if (usage === 10 && name) {
      panel.menu = { merge: await client.mergePreview(name) }
      return 'Git confirm merge ' + name
    }
    if (usage === 76 && name && name !== menu.current) {
      menu.remove = true
      return 'Git confirm delete ' + name
    }
    const op = menu.remove ? 'delete' : menu.name !== undefined ? 'create' : usage === 16 ? 'merge' : 'switch'
    if (!name || (usage !== 40 && usage !== 16)) return
    if (op !== 'delete') checkGitBuffers(client)
    await client.branch(op, name)
    result = 'Git ' + op + ' ' + name
  }
  panel.menu = null
  for (const doc of docs) {
    if (!doc.remote && doc.path.startsWith(client.root + '/')) refreshFile(doc.path)
  }
  return result
}

async function gitKey (usage, char) {
  let panel = ui.git
  if (panel?.busy) return
  if (!panel) {
    const root = repository(ui.active.path, process.cwd())
    if (!root) return paint('No Git repository. Run /vol/code/git init in the project terminal.')
    ui.popup = ui.search = null
    panel = ui.git = { client: new Git(root), items: [], index: 0 }
    usage = 21
  } else if (usage === 41 || usage === 10 && !char) {
    panel.error = ''
    if (panel.menu?.rebase?.confirm) panel.menu.rebase.confirm = false
    else if (panel.menu?.lines) delete panel.menu.lines
    else if (panel.menu?.pending) delete panel.menu.pending
    else if (panel.menu) panel.menu = null
    else if (panel.message !== undefined) delete panel.message
    else ui.git = null
    return paint('Ready')
  }
  const { client, items, index } = panel
  const item = items[index]
  const path = item && join(client.root, item.path)
  panel.error = ''
  if (panel.message !== undefined && usage !== 40) {
    if (usage === 42) panel.message = panel.message.slice(0, -1)
    else if (char && panel.message.length < 240) panel.message += char
    return paint()
  }
  const menu = panel.menu
  if ((menu?.pending === 'amend' || menu?.pending === 'save') && usage !== 40) {
    if (usage === 42) menu.note = menu.note.slice(0, -1)
    else if (char && menu.note.length < 120) menu.note += char
    return paint('Git message length ' + menu.note.length)
  }
  if (menu?.name !== undefined && usage !== 40) {
    if (usage === 42) menu.name = menu.name.slice(0, -1)
    else if (char && menu.name.length < 120) menu.name += char
    return paint()
  }
  if (menu?.rebase && !menu.rebase.confirm) return paint(editRebase(menu.rebase, usage))
  if (menu && (menu.step || menu.rebase || menu.target || menu.remove || menu.merge) && usage !== 40) return
  if (menu && !menu.entries && [81, 82].includes(usage)) {
    const count = menu.names?.length ?? menu.plan.hunks.length
    if (count) menu.index = (menu.index + count + (usage === 81 ? 1 : -1)) % count
    menu.top = menu.offset = 0
    return paint()
  }
  if (menu?.plan && [75, 78, 79, 80].includes(usage)) {
    const rows = Math.max(1, Math.floor((ui.height - 242) / 23))
    if (usage < 79) menu.top = Math.max(0, Math.min(menu.plan.hunks[menu.index].lines.length - rows,
      menu.top + (usage === 78 ? rows : -rows)))
    else menu.offset = Math.max(0, menu.offset + (usage === 79 ? 8 : -8))
    return paint()
  }
  if (!menu && (usage === 81 || usage === 82)) {
    if (items.length) panel.index = (index + items.length + (usage === 81 ? 1 : -1)) % items.length
    return paint()
  }
  panel.busy = true
  if (!menu?.entries || usage === 40) paint('Git working')
  let status
  try {
    if (panel.message !== undefined) {
      const id = await client.commit(panel.message, panel.snapshot)
      delete panel.message
      status = 'Git committed ' + id
    } else if (menu || [4, 5, 9, 10, 11, 13, 14, 15, 18, 19, 23, 25, 27, 28, 29].includes(usage)) {
      status = await gitOperation(panel, usage, item, path, char)
      if (panel.menu) return
    } else if (usage === 6) {
      if (panel.operation) throw new Error('Use X to continue the active Git operation')
      if (items.some(row => row.conflict)) throw new Error('Resolve and stage conflicts before committing')
      if (!panel.merge && !items.some(row => row.staged)) throw new Error('Stage changes first')
      if (!panel.snapshot) throw new Error('Refresh Git status before committing')
      panel.message = ''
      status = 'Git commit message'
      return
    } else if (usage === 40 && item) {
      const doc = openFile(path)
      if (item.conflict) {
        if (doc.dirty || doc.external || sourceText(path) !== doc.text) throw new Error('Save or reload before reviewing Git stages')
        const stages = await client.stages(item)
        const review = compare(stages.base, stages.ours, stages.theirs)
        const first = review.conflicts[0] || review.chunks.find(chunk => chunk.kind !== 'same')
        activate(doc)
        ui.review = { ...review, doc, version: doc.version, disk: doc.text, git: { client, item, listing: stages.listing },
          top: Math.max(0, (first?.row || 0) - 6) }
        status = 'Git conflicts ' + review.conflicts.length
      } else {
        activate(doc)
        status = 'Opened ' + doc.base
      }
      ui.git = null
      return
    } else if (item && (usage === 7 || usage === 12)) {
      if (item.conflict) throw new Error('Press Enter to review the conflict')
      const staged = usage === 12
      if (staged && !item.staged) throw new Error('No staged changes')
      const blob = ref => client.command('cat-file', 'blob', ref + ':' + item.path)
      const left = staged ? item.code[0] === 'A' ? '' : await blob('HEAD')
        : item.code === '??' || item.code[0] === 'D' ? '' : await blob('')
      const right = staged ? item.code[0] === 'D' ? '' : await blob('')
        : item.code[1] === 'D' ? '' : sourceText(path)
      if (left.includes('\0') || right.includes('\0')) throw new Error('Binary diff unavailable')
      const review = compare(left, left, right)
      ui.review = { ...review, doc: { base: basename(path) }, diff: staged ? 'Staged' : 'Working tree',
        top: Math.max(0, (review.chunks.find(chunk => chunk.kind !== 'same')?.row || 0) - 6) }
      status = 'Git diff ' + ui.review.diff
      return
    } else if (usage === 22 && item) {
      checkGitBuffers(client, path)
      await client.stage(item)
      status = 'Git staged ' + item.path
    } else if (usage === 24 && item) {
      await client.unstage(item)
      status = 'Git unstaged ' + item.path
    } else if (usage !== 21) return
    panel.snapshot = null
    const state = await client.status()
    if (state.merge || state.items.some(row => row.staged)) panel.snapshot = await client.snapshot()
    Object.assign(panel, state)
    const focus = (menu?.merge || state.operation) && state.items.some(row => row.conflict)
      ? state.items.findIndex(row => row.conflict)
      : state.items.findIndex(row => join(client.root, row.path) === (path || ui.active.path))
    panel.index = focus >= 0 ? focus : Math.max(0, Math.min(index, state.items.length - 1))
    status ??= 'Git status ' + state.branch + ' ' + state.items.length
    if (trace) console.error('Git index', state.items.map(row => row.code + ' ' + row.path).join(' | '))
  } catch (error) {
    panel.error = error.message
    status = 'Git error ' + error.message
  } finally {
    panel.busy = false
    paint(status)
  }
}

function startReview (doc) {
  const disk = sourceText(doc.path)
  const review = compare(doc.saved, doc.text, disk)
  const first = review.conflicts[0] || review.chunks.find(chunk => chunk.kind !== 'same')
  if (!first) return paint('No differences')
  ui.popup = ui.search = null
  ui.review = { ...review, doc, version: doc.version, top: Math.max(0, first.row - 6) }
  paint('Compare ' + doc.base + ' conflicts ' + review.conflicts.length)
}

async function reviewKey (usage) {
  const review = ui.review
  const { doc, conflicts, disk, index } = review
  const item = conflicts[index]
  const rows = Math.max(1, Math.floor((ui.height - 185) / 23))
  if (review.busy) return
  if (usage === 41 || (usage === 40 && review.diff)) { ui.review = null; return paint('Comparison closed') }
  if (usage === 40) {
    if (conflicts.some(chunk => !chunk.choice)) {
      review.warning = 'Resolve every conflict before applying'
      return paint(review.warning)
    }
    if (review.git) {
      review.busy = true
      const { client, item, listing } = review.git
      try {
        if (listing !== await client.command('ls-files', '-u', '-z', '--', item.path)) {
          review.warning = 'Index changed. Close and review again.'
          return paint(review.warning)
        }
      } finally { review.busy = false }
    }
    ui.review = null
    if (doc.version !== review.version || sourceText(doc.path) !== disk) {
      return paint('File changed during review. Ctrl N to compare again')
    }
    if (!review.git && disk === doc.saved) return paint('Comparison closed')
    const result = mergedText(review)
    if (Buffer.byteLength(result) > 2 * 1024 * 1024) return paint('Merge exceeds the 2 MiB editor limit')
    const before = settings.points.get(doc.path)
    const after = before?.size ? relocate(before, anchors(before, doc.text), result, doc.text) : before
    // The disk snapshot becomes the new save guard. Local edits and point
    // coordinates remain undoable independently of this disk version.
    if (before) {
      settings.reload(doc.path, disk, doc.saved)
      const onDisk = settings.points.get(doc.path)
      settings.unsaved.set(doc.path, onDisk)
      settings.points.set(doc.path, after)
      debug.persist()
    }
    doc.undo.push({ start: 0, end: result.length, text: doc.text, cursor: doc.cursor, before, after })
    if (doc.undo.length > 500) doc.undo.shift()
    doc.redo = []
    doc.saved = disk
    doc.text = result
    doc.external = null
    doc.newline = result.includes('\r\n') ? '\r\n' : '\n'
    doc.cursor = doc.boundary(Math.min(doc.cursor, result.length))
    doc.version++
    doc.checked = false
    doc.issues = []
    if (!doc.dirty) settings.unsaved.delete(doc.path)
    changedDocument(doc)
    return paint('Merged ' + doc.base + (doc.dirty ? '  Ctrl S to save' : '  Matches disk'))
  }
  review.warning = ''
  if (usage === 43 && item) {
    review.index = (index + 1) % conflicts.length
    review.top = Math.max(0, conflicts[review.index].row - 4)
  } else if (!review.diff && usage === 5) review.base = !review.base
  else if (usage === 79 || usage === 80) review.offset = Math.max(0, review.offset + (usage === 79 ? 8 : -8))
  else if (usage === 74) review.top = 0
  else if (usage === 77) review.top = review.rows
  else if ([81, 82, 75, 78].includes(usage)) review.top += (usage === 81 || usage === 78 ? 1 : -1) * (usage < 80 ? rows : 1)
  else if (item && usage >= 30 && usage <= 33) {
    item.choice = ['local', 'disk', 'both', 'base'][usage - 30]
    item.label = review.git ? ['ours', 'theirs', 'both', 'base'][usage - 30] : item.choice
    return paint('Conflict ' + (index + 1) + ' chose ' + item.label)
  }
  review.top = Math.max(0, Math.min(review.top, review.rows - rows))
  paint()
}

// SrvrOS key events use USB HID usages, including on PS/2.
function key (usage, code, modifiers) {
  const doc = ui.active
  const ctrl = modifiers & 0x11
  const char = code >= 32 ? String.fromCodePoint(code) : ''
  generation++
  if (ctrl && usage === 20) {
    if (!confirmExit && (docs.some(d => d.dirty) || task?.running || shell?.running || nodeSession?.running)) {
      confirmExit = true
      return showPanel(null, 'Ctrl Q again to discard edits and stop sessions')
    }
    stopping = true
    clearTimeout(timer)
    if (silver) screen.stdin.write('Q\n')
    else screen.stdin.end()
    return
  }
  confirmExit = false
  if (debug.current.pause?.console) return debug.current.console.key(usage, char, ctrl, modifiers & 0x22).catch(report)
  if (debug.current.pause?.details) return inspectKey(debug.current.pause, usage)
  if (ui.expression) return expressionKey(ui.expression, usage, char, ctrl)
  const terminalInput = ['shell', 'npm'].includes(ui.panel?.kind)
  if (ui.breakpoints) return managePoints(usage, char, ctrl)
  if (ui.review) return reviewKey(usage).catch(report)
  if (ui.git || (ctrl && (modifiers & 0x22) && usage === 10 && !terminalInput && !doc.remote)) return gitKey(usage, char).catch(report)
  if (ctrl && usage === 17 && !terminalInput && !doc.remote) return startReview(doc)
  if (ctrl && !terminalInput && (modifiers & 0x22) && usage === 21 && !doc.remote) {
    if (doc.dirty && doc.confirmReload !== generation - 1) {
      doc.confirmReload = generation
      doc.external = 'Press Ctrl Shift R again to discard your edits and reload from disk.'
      return paint('Confirm reload')
    }
    return refreshFile(doc.path, true)
  }
  if (ctrl && !terminalInput && usage === 16) {
    ui.popup = ui.search = null
    const items = debug.entries()
    const line = doc.position().line
    ui.breakpoints = { index: Math.max(0, items.findIndex(row => row.file === doc.path && row.line === line)) }
    return paint('Breakpoints ' + items.length)
  }
  if (ctrl && !terminalInput && usage === 27) return debug.cycleExceptions().catch(report)
  if (ctrl && !terminalInput && (usage === 23 || usage === 8)) {
    const frame = debug.current.pause?.frame
    const inspect = usage === 8
    const line = doc.position().line
    const point = debug.point(doc.path, line)
    ui.popup = ui.search = null
    const kind = inspect ? (frame && !(modifiers & 0x22) ? 'Evaluate' : 'Watch') : point?.expression ? point.kind : 'Condition'
    ui.expression = { doc, line, frame, kind, index: settings.watches.length,
      text: inspect ? '' : point?.expression || '' }
    return paint('Enter expression')
  }
  if (ctrl && usage === 18 && debug.target?.sources && !debug.current.pause) {
    const items = [...debug.target.sources].map(([file, source]) => ({
      file, name: source.name, command: 'Read only'
    })).sort((a, b) => a.name.localeCompare(b.name))
    if (!items.length) return paint('No additional remote sources')
    return showPanel({ kind: 'sources', items, index: 0, title: 'REMOTE SOURCES', project: debug.target.remoteRoot }, 'Remote sources ' + items.length)
  }
  if (ctrl && usage === 15 && debug.target) return debug.cycle()
  if (ctrl && usage === 11) {
    if (debug.ws || nodeSession?.running || vite || changingServer) return paint('Stop or detach the current session first')
    const config = join(import.meta.dirname, 'attach.json')
    if (!existsSync(config)) return paint('Configure code/attach.json with endpoint and remoteRoot')
    if (docs.some(d => d.project === doc.project && d.dirty)) return paint('Save project edits before attaching')
    const { endpoint, remoteRoot, mapBase } = JSON.parse(readFileSync(config, 'utf8'))
    const url = new URL(endpoint)
    if (!['ws:', 'wss:'].includes(url.protocol) || url.username || url.password ||
        typeof remoteRoot !== 'string' || !remoteRoot.startsWith('/') || remoteRoot.includes('\0') || remoteRoot.endsWith('/')) return paint('Invalid Node inspector configuration')
    return debug.connect(doc.project, { endpoint, target: { remoteRoot, mapBase }, test: trace && existsSync(join(import.meta.dirname, 'node-test')) })
  }
  if (ctrl && (usage === 10 || usage === 14)) {
    if (nodeSession?.running) return nodeSession.stop()
    if (debug.ws || vite || changingServer) return paint('Stop Vite or detach the debugger first')
    if (!/\.[cm]?[jt]s$/.test(doc.path) || /\.d\.[cm]?ts$/.test(doc.path)) return paint('Open a Node JS or TS entry file')
    const workspace = workspaceRoot(doc.project)
    if (docs.some(d => (d.dirty || d.external) && d.path.startsWith(workspace + '/'))) return paint('Save workspace edits before debugging')
    nodeSession = new NodeSession(ui, debug, doc, panelUpdate, trace && existsSync(join(import.meta.dirname, 'node-test')))
    showPanel(nodeSession, 'Launching Node')
    nodeSession.closed = nodeSession.run(usage === 14)
    return
  }
  if (usage === 69) {
    if (debug.ws) return debug.disconnect()
    if (!vite) return paint('Start Vite with F5 first')
    const config = join(import.meta.dirname, 'debug.json')
    if (!existsSync(config)) return paint('Launch with --debug and --chromium')
    return debug.connect(vite.project, JSON.parse(readFileSync(config, 'utf8')))
  }
  if (usage === 66) return debug.toggle(doc.path, doc.position().line)
  if (debug.current.pause) {
    const state = debug.current.pause
    if (!ctrl && usage === 6) return debug.current.console.open()
    if (!ctrl && usage === 25) {
      const item = state.vars[state.selected]
      if (item?.scopeNumber === undefined && !(item?.parent && item.writable)) return paint('Read only. Select a binding or writable property')
      ui.expression = { doc, frame: state.frame, item, kind: 'Variable', text: '' }
      return paint((item.parent ? 'Edit property ' : 'Edit variable ') + item.name)
    }
    if (!ctrl && usage === 22) {
      const full = !state.frames.length
      state.details = { rows: full ? state.stack : state.frames, full, index: state.index, offset: 0 }
      return paint((full ? 'Runtime stack ' : 'Project stack ') + state.details.rows.length)
    }
    if (!ctrl && usage === 27) return showException(debug.current).catch(error => paint('Inspect failed ' + error.message))
    const action = ctrl ? ({ 21: 'resume', 13: 'stepOver', 24: 'stepOut' })[usage]
      : usage === 68 ? (modifiers & 0x22 ? 'stepOut' : 'stepInto') : undefined
    if (action) return debug.current.call('Debugger.' + action).catch(report)
    if (usage === 40) return debug.current.expand().catch(report)
    if ((usage === 79 || usage === 80) && state.frames.length) {
      return debug.current.frame((state.index + state.frames.length + (usage === 79 ? 1 : -1)) % state.frames.length).catch(report)
    }
    if ((usage === 81 || usage === 82) && state.vars.length) {
      state.selected = (state.selected + state.vars.length + (usage === 81 ? 1 : -1)) % state.vars.length
      return paint()
    }
    return
  }
  if (ctrl && usage === 7 && nodeSession) {
    return showPanel(ui.panel === nodeSession ? null : nodeSession, 'Debug output')
  }
  if (debug.ws && ctrl && usage === 21) return debug.current.call('Debugger.pause').catch(report)
  if (usage === 61 || (ctrl && usage === 53)) {
    if (ui.panel === shell && shell) return showPanel(null, 'Ready')
    if (!shell?.running) shell = terminal(ui, doc.project, null, panelUpdate)
    return showPanel(shell, 'Terminal ' + shell.project)
  }
  if (usage === 64) {
    if (ui.panel?.kind === 'npm' || ui.panel?.kind === 'scripts') return showPanel(null, 'Ready')
    if (task && (task.running || (modifiers & 0x22))) return showPanel(task, task.title)
    const items = scripts(doc.project)
    return showPanel({ kind: 'scripts', cwd: doc.project, items, index: 0, project: basename(doc.project) },
      'Scripts ' + basename(doc.project) + ' ' + items.map(i => i.name).join(' '))
  }
  if (ctrl && (usage === 19 || (usage === 9 && (modifiers & 0x22)))) {
    return showPanel({ kind: 'search', query: '', items: [], index: 0, info: 'Type to search all projects' }, 'Project search')
  }
  if (ui.panel) return panelKey(ui.panel, usage, code, modifiers, char)
  if (ctrl && usage === 26) return closeTab(doc)
  if ((ctrl && usage === 43) || usage === 63) {
    return activate(docs[(docs.indexOf(doc) + (modifiers & 0x22 ? docs.length - 1 : 1)) % docs.length])
  }
  if (ctrl && usage === 5) {
    ui.search = ui.popup = null
    project.focus = !project.focus
    return project.focus ? browse(0) : activate(doc)
  }
  if (project.focus) {
    if (usage === 41) return activate(doc)
    return browse(usage)
  }
  if (ui.search !== null) {
    if (usage === 41 || usage === 40) { ui.search = null; return paint('Ready') }
    if (usage === 42) ui.search = ui.search.slice(0, -1)
    else ui.search += char
    return find(doc, usage === 60)
  }
  if (ui.popup?.index >= 0) {
    const { items, index, prefix } = ui.popup
    if (usage === 81 || usage === 82) {
      ui.popup.index = (index + (usage === 81 ? 1 : -1) + items.length) % items.length
      return paint()
    }
    if (usage === 40 || usage === 43) {
      ui.popup = null
      const item = items[index]
      const start = item.start ?? doc.cursor - prefix.length
      edit(doc, start, item.end ?? doc.cursor, item.replacement ?? item.label)
      if (item.cursor !== undefined) {
        doc.cursor = start + item.cursor
        paint()
      }
      return
    }
  }
  ui.popup = null
  const pos = doc.position()
  const at = doc.cursor
  if (ctrl) {
    if (usage === 12) return command(doc, 'hover').catch(report)
    if (usage === 22) {
      if (doc.remote) return paint('Read-only remote source')
      if (!doc.dirty) return paint('Saved')
      doc.save()
      if (ui.online && doc.language && !doc.web) for (const s of servers) s.notify('didSave', { textDocument: doc.id })
      return paint('Saved')
    }
    if (usage === 29 || usage === 28) return edit(doc, 0, 0, '', usage === 29 ? 'undo' : 'redo')
    if (usage === 44) return command(doc, 'completion').catch(report)
    if (usage === 9) { ui.search = ''; return paint('Find   F3 next   Enter accept') }
    if (usage === 74 || usage === 77) doc.cursor = usage === 74 ? 0 : doc.text.length
  } else if (usage === 58 || usage === 59) {
    return command(doc, usage === 58 ? 'hover' : 'fix').catch(report)
  } else if (usage === 62) {
    if (debug.target?.remoteRoot) return paint('Detach Node with F12 first')
    if (nodeSession?.running) return paint('Stop Node with Ctrl G first')
    if (!changingServer) changingServer = toggle(doc).catch(report).finally(() => { changingServer = null })
    return
  } else if (usage === 65 && doc.issues.length) {
    const offsets = doc.issues.map(d => doc.offset(d.range.start)).sort((a, b) => a - b)
    doc.cursor = offsets.find(o => o > at) ?? offsets[0]
  } else if (usage === 74 || usage === 77) {
    doc.cursor = doc.offset({ line: pos.line, character: usage === 74 ? 0 : Infinity })
  } else if ([81, 82, 75, 78].includes(usage)) {
    const step = usage === 81 || usage === 78 ? 1 : -1
    const delta = step * (usage < 80 ? Math.floor((ui.height - 258) / 23) : 1)
    doc.cursor = doc.offset({ line: Math.max(0, pos.line + delta), character: pos.character })
  } else if (usage === 80 || usage === 79) {
    const direction = usage === 80 ? -1 : 1
    doc.cursor = doc.boundary(at + direction, direction)
  } else if (usage === 42 && at) return edit(doc, doc.boundary(at - 1), at, '')
  else if (usage === 76 && at < doc.text.length) return edit(doc, at, doc.boundary(at + 1, 1), '')
  else if (usage === 40 || usage === 43 || char) return edit(doc, at, at, usage === 40 ? doc.newline : usage === 43 ? '  ' : char)
  paint('Ready')
}

const starting = start().catch(report)
for await (const line of events) {
  const [type, a, b, c] = line.split(' ')
  if (type === 'S') { ui.width = +a; ui.height = +b; shell?.resize(); task?.resize(); paint() }
  if (type === 'P') {
    if (trace) console.error(stamp)
    painting = false
    if (changed) { changed = false; paint() }
  }
  if (type === 'W' && ui.review) reviewKey(+a > 0 ? 81 : 82).catch(report)
  if (type === 'W' && !stopping && !ui.expression && !ui.breakpoints && !ui.review && !ui.git) {
    if (debug.current.pause) key(+a > 0 ? 81 : 82, 0, 0)
    else if (ui.panel?.items) panelKey(ui.panel, +a > 0 ? 81 : 82)
    else if (ui.panel) ui.panel.page(+a < 0)
    else if (project.focus) browse(+a > 0 ? 81 : 82)
    else key(+a > 0 ? 81 : 82, 0, 0)
  }
  if (type === 'M' && !debug.current.pause?.console && !debug.current.pause?.details && !stopping && !ui.expression && !ui.breakpoints && !ui.review && !ui.git) {
    if (!silver) ui.pointer = { x: +a, y: +b }
    if (+c) {
      generation++
      ui.search = ui.popup = null
      confirmExit = false
      const target = hit(ui, +a, +b)
      try {
        if (target?.breakpoint !== undefined) {
          debug.toggle(ui.active.path, target.breakpoint)
          continue
        }
        if (debug.current.pause) {
          if (target?.frame !== undefined) debug.current.frame(target.frame).catch(report)
          if (target?.variable !== undefined) {
            debug.current.pause.selected = target.variable
            paint()
            debug.current.expand().catch(report)
          }
          continue
        }
        if (target?.panel) {
          if (target.close) showPanel(null, 'Ready')
          else if (target.index !== undefined) {
            ui.panel.index = target.index
            selectItem(ui.panel)
          }
          continue
        }
        ui.panel = null
        if (target?.tab) {
          if (target.close) closeTab(target.tab)
          else activate(target.tab)
          continue
        }
        if (target?.entry !== undefined) {
          project.select(target.entry)
          project.focus = true
          browse(40)
          continue
        }
      } catch (error) { report(error); continue }
      project.focus = false
      const { line, character } = ui.active.position()
      ui.status = 'Cursor ' + (line + 1) + ':' + (character + 1)
      if (!ui.active.checked) schedule()
    }
    paint()
  }
  if (type === 'K' && !stopping) {
    try { key(+a, +b, +c) } catch (error) { report(error) }
  }
}
stopping = true
external.close()
clearTimeout(timer)
clearTimeout(searchTimer)
debug.disconnect()
await Promise.all([shell?.close(), task?.close(), nodeSession?.running && nodeSession.stop()])
await starting
await changingServer
if (vite) await stopVite()
if (servers) {
  for (const doc of docs) if (doc.language && !doc.web) for (const s of servers) s.notify('didClose', { textDocument: doc.id })
  await Promise.all(servers.map(s => s.close()))
}
const [exit] = await closed
if (exit !== 0) throw new Error('Screen exited ' + exit)
console.error('Code closed')
