import { spawn } from 'node:child_process'
import { readFileSync } from 'node:fs'
import { basename, join } from 'node:path'

export function scripts (cwd) {
  const pkg = JSON.parse(readFileSync(join(cwd, 'package.json'), 'utf8'))
  return Object.entries(pkg.scripts ?? {})
    .filter(([name, command]) => name && !name.includes('\0') && typeof command === 'string')
    .map(([name, command]) => ({ name, command }))
}

export function geometry (width, height) {
  const columns = Math.min(160, Math.max(20, Math.floor((width - 40) / 10)))
  const rows = Math.min(32, Math.max(4, Math.floor((height - 270) / 44) + 2))
  return { columns, rows, top: height - 82 - rows * 22 }
}

// A stream read can contain part of a frame or multiple complete frames.
export function decoder (publish) {
  let bytes = Buffer.alloc(0)
  return chunk => {
    bytes = Buffer.concat([bytes, chunk])
    while (bytes.length >= 20) {
      const [cols, rows, x, y, scroll] = [0, 4, 8, 12, 16].map(i => bytes.readUInt32LE(i))
      if (!cols || !rows || cols > 160 || rows > (y === 0xffffffff ? 576 : 64)) throw new Error('Invalid terminal dimensions')
      const size = 20 + rows * cols * 4
      if (bytes.length < size) break
      const lines = []
      let offset = 20
      for (let row = 0; row < rows; row++) {
        let line = ''
        for (let col = 0; col < cols; col++, offset += 4) line += String.fromCodePoint(bytes.readUInt32LE(offset))
        lines.push(line.trimEnd())
      }
      bytes = bytes.subarray(size)
      publish({ x, y, scroll, lines })
    }
  }
}

export function terminal (ui, cwd, script, update) {
  const { columns, rows } = geometry(ui.width, ui.height)
  const args = [String(columns), String(rows)]
  if (script) args.push(script)
  const child = spawn(import.meta.dirname + '/pty', args, {
    cwd, stdio: ['pipe', 'pipe', 'inherit'],
    env: { ...process.env, PATH: '/fat/bin:/:/fat', PWD: cwd, TERM: 'vt100',
      HISTFILE: '', PS1: '\\w $ ', npm_config_progress: 'false' }
  })
  const panel = {
    kind: script ? 'npm' : 'shell', title: script ? 'npm run ' + script : 'Terminal',
    project: basename(cwd), lines: [], running: true,
    page (up) {
      if (panel.running) return panel.send(1, up ? 1 : 0, 0)
      if (!panel.archive) return
      const { rows } = geometry(ui.width, ui.height)
      const offset = up === null ? panel.scroll : panel.scroll + rows * (up ? 1 : -1)
      panel.scroll = Math.max(0, Math.min(panel.archive.length - rows, offset))
      const end = panel.archive.length - panel.scroll
      panel.lines = panel.archive.slice(Math.max(0, end - rows), end)
      update(panel)
    },
    send (usage, code, modifiers) {
      if (!panel.running || child.stdin.destroyed) return
      const input = Buffer.alloc(12)
      input.writeUInt32LE(usage)
      input.writeUInt32LE(code, 4)
      input.writeUInt32LE(modifiers, 8)
      child.stdin.write(input)
    },
    resize () {
      if (!panel.running) return panel.page(null)
      const { columns, rows } = geometry(ui.width, ui.height)
      panel.send(0, columns, rows)
    },
    close () {
      child.stdin.end()
      return panel.closed
    }
  }
  child.stdin.on('error', error => { if (error.code !== 'EPIPE') update(panel, error.message) })
  child.stdout.on('data', decoder(frame => {
    if (frame.y === 0xffffffff) {
      panel.archive = frame.lines
      return
    }
    Object.assign(panel, frame)
    update(panel)
  }))
  child.on('error', error => { panel.error = error.message })
  panel.closed = new Promise(resolve => child.once('close', (code, signal) => {
    panel.running = false
    if (panel.archive) {
      panel.scroll = 0
      panel.lines = panel.archive.slice(-geometry(ui.width, ui.height).rows)
    }
    panel.result = panel.error ?? 'exit ' + (signal || code)
    update(panel, panel.title + ' ' + panel.project + ' ' + panel.result)
    resolve()
  }))
  return panel
}
