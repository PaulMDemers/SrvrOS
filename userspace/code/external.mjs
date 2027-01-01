// Watch parent directories so an atomic rename does not retire the watch.
import { readFileSync, realpathSync, statSync, watch } from 'node:fs'
import { dirname, join } from 'node:path'
import { hash } from 'node:crypto'
import { edits } from './merge.mjs'

export function sourceText (file) {
  const info = statSync(file)
  if (realpathSync(file) !== file || !info.isFile() || info.size > 2 * 1024 * 1024) throw new Error('Unavailable source')
  const text = new TextDecoder('utf-8', { fatal: true, ignoreBOM: true }).decode(readFileSync(file))
  if (text.includes('\0')) throw new Error('Binary source')
  return text
}

export function subscriptions (refresh, fail) {
  const listeners = new Map()
  const timers = new Map()
  let files = new Set()
  function notify (file) {
    if (!files.has(file)) return
    clearTimeout(timers.get(file))
    timers.set(file, setTimeout(() => {
      timers.delete(file)
      if (files.has(file)) refresh(file)
    }, 120))
  }
  function update (paths) {
    files = new Set(paths.filter(file => !file.startsWith('remote:/')))
    const dirs = new Set([...files].map(dirname))
    for (const [dir, handle] of listeners) {
      if (dirs.has(dir)) continue
      handle.close()
      listeners.delete(dir)
    }
    for (const dir of dirs) {
      if (listeners.has(dir)) continue
      try {
        const handle = watch(dir, (event, name) => {
          if (name) notify(join(dir, name))
          else for (const file of files) if (dirname(file) === dir) notify(file)
        })
        listeners.set(dir, handle)
        handle.on('error', error => {
          handle.close()
          listeners.delete(dir)
          fail(error)
        })
      } catch (error) { fail(error) }
    }
  }
  return { update, close () {
    update([])
    for (const timer of timers.values()) clearTimeout(timer)
    timers.clear()
  } }
}

// Persist fingerprints, not source text. A unique statement can move past
// unrelated edits. Use context to distinguish duplicate lines or an edit
// to the marked statement itself. Leave ambiguous matches disabled.
const key = text => text === undefined ? '' : hash('sha256', text.trim()).slice(0, 24)

// A named declaration can survive a changed initializer and simultaneous
// edits to adjacent lines. Avoid guessing when multiple scopes match.
function declaration (line) {
  const name = /^\s*(?:export\s+)?(?:const|let|var|class|(?:async\s+)?function)\s+([\w$]+)/.exec(line)?.[1]
  return key(name)
}

export function anchors (points, text) {
  const lines = text.split('\n')
  const result = new Map()
  for (const line of points.keys()) {
    if (line < lines.length) result.set(line, [key(lines[line]), key(lines[line - 1]), key(lines[line + 1]), declaration(lines[line]), key(lines[line - 2]), key(lines[line + 2])])
  }
  return result
}

export function relocate (points, saved, text, original) {
  if (!points?.size || !saved?.size) return points
  const lines = text.split('\n')
  const unchanged = line => {
    const hint = saved.get(line)
    return !hint || (key(lines[line]) === hint[0] && key(lines[line - 1]) === hint[1] &&
      key(lines[line + 1]) === hint[2])
  }
  // Avoid scanning the file on a normal reopen. Identical blocks should
  // retain their exact positions when all three fingerprints still match.
  const stable = new Map([...points].filter(([line]) => unchanged(line)))
  if (stable.size === points.size) return points
  const aligned = new Map()
  if (original !== undefined) {
    const old = original.split('\n')
    let from = 0
    let delta = 0
    const marks = [...points.keys()].sort((a, b) => a - b)
    let cursor = 0
    for (const edit of edits(old, lines).concat({ start: old.length, end: old.length, lines: [] })) {
      while (cursor < marks.length && marks[cursor] < edit.start) {
        const line = marks[cursor++]
        if (line >= from) aligned.set(line, line + delta)
      }
      from = edit.end
      delta += edit.lines.length - (edit.end - edit.start)
    }
  }
  const wanted = new Set([...saved.values()].flat())
  const index = new Map()
  const names = new Map()
  for (let i = 0; i < lines.length; i++) {
    const name = declaration(lines[i])
    if (name && wanted.has(name)) names.set(name, names.has(name) ? -1 : i)
    const id = key(lines[i])
    if (!wanted.has(id)) continue
    if (!index.has(id)) index.set(id, [])
    index.get(id).push(i)
  }
  const moved = new Map(stable)
  const unresolved = []
  for (const [line, point] of points) {
    if (stable.has(line)) continue
    const [at, prev, next, name, above, below] = saved.get(line)
    let matches = index.get(at) || []
    if (matches.length > 1) {
      const both = matches.filter(i => key(lines[i - 1]) === prev && key(lines[i + 1]) === next)
      matches = both.length ? both : matches.filter(i => key(lines[i - 1]) === prev || key(lines[i + 1]) === next)
    } else if (!matches.length && prev && next) {
      matches = (index.get(prev) || []).filter(i => key(lines[i + 2]) === next).map(i => i + 1)
    }
    if (matches.length > 1 && above && below) {
      const context = matches.filter(i => key(lines[i - 2]) === above && key(lines[i + 2]) === below)
      if (context.length === 1) matches = context
    }
    if (matches.length !== 1 && aligned.has(line) && matches.includes(aligned.get(line))) {
      matches = [aligned.get(line)]
    }
    if (matches.length !== 1 && name && names.get(name) >= 0) matches = [names.get(name)]
    if (matches.length === 1 && !moved.has(matches[0])) moved.set(matches[0], point)
    else unresolved.push([line, point])
  }
  for (const [line, point] of unresolved) {
    if (!moved.has(line)) moved.set(line, { ...point, disabled: true })
  }
  return new Map([...moved].sort(([a], [b]) => a - b))
}
