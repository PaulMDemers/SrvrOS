import { readdirSync } from 'node:fs'
import { readFile, stat, readdir } from 'node:fs/promises'
import { basename, dirname, join, relative } from 'node:path'

function included (entry) {
  return (entry.isDirectory() || entry.isFile()) && !entry.name.startsWith('.srvr-code-') && !['.git', 'dist', 'node_modules'].includes(entry.name)
}

// Read one directory per expansion. Keep dependency trees, generated output
// and links out of traversal, especially workspace links back to a parent.
export class Project {
  constructor (roots) {
    this.entries = roots.map(path => ({ path, name: basename(path), directory: true, depth: 0 }))
    this.index = this.top = 0
    this.focus = false
  }

  get current () { return this.entries[this.index] }

  select (index) {
    this.index = Math.max(0, Math.min(this.entries.length - 1, index))
    return this.current
  }

  toggle () {
    const entry = this.current
    if (!entry.directory) return entry.path
    if (entry.open) {
      let end = this.index + 1
      while (this.entries[end]?.depth > entry.depth) end++
      this.entries.splice(this.index + 1, end - this.index - 1)
    } else {
      const children = readdirSync(entry.path, { withFileTypes: true })
        .filter(included)
        .map(d => ({ path: join(entry.path, d.name), name: d.name, directory: d.isDirectory(), depth: entry.depth + 1 }))
        .sort((a, b) => b.directory - a.directory || (a.name < b.name ? -1 : a.name > b.name ? 1 : 0))
      this.entries.splice(this.index + 1, 0, ...children)
    }
    entry.open = !entry.open
  }

  navigate (key) {
    const entry = this.current
    if (key === 81 || key === 82) this.select(this.index + (key === 81 ? 1 : -1))
    if (key === 74) this.select(0)
    if (key === 77) this.select(this.entries.length - 1)
    if (key === 40) return this.toggle()
    if (key === 79 && entry.directory) {
      if (!entry.open) this.toggle()
      else if (this.entries[this.index + 1]?.depth > entry.depth) this.select(this.index + 1)
    }
    if (key === 80) {
      if (entry.open) this.toggle()
      else if (entry.depth) this.select(this.entries.findIndex(d => d.path === dirname(entry.path)))
    }
  }
}

// Literal, case-sensitive matches with UTF-16 offsets, just like the editor.
// Work a file at a time so input can cancel traversal between filesystem calls.
export async function search (roots, docs, query, cancelled, limit = 200) {
  const open = new Map(docs.map(doc => [doc.path, doc.text]))
  const seen = new Set()
  const matches = []
  let skipped = 0
  async function walk (path) {
    if (seen.has(path)) return
    seen.add(path)
    const entries = (await readdir(path, { withFileTypes: true })).filter(included)
    entries.sort((a, b) => a.name < b.name ? -1 : a.name > b.name ? 1 : 0)
    for (const entry of entries) {
      if (cancelled() || matches.length >= limit) return
      const file = join(path, entry.name)
      try {
        if (entry.isDirectory()) {
          await walk(file)
          continue
        }
        let text = open.get(file)
        if (text === undefined) {
          if ((await stat(file)).size > 2 * 1024 * 1024) { skipped++; continue }
          text = new TextDecoder('utf-8', { fatal: true, ignoreBOM: true }).decode(await readFile(file))
          if (text.includes('\0')) { skipped++; continue }
        }
        let line = 1
        let start = 0
        for (let at = text.indexOf(query); at >= 0; at = text.indexOf(query, at + query.length)) {
          while (start < at) {
            const next = text.indexOf('\n', start)
            if (next < 0 || next >= at) break
            start = next + 1
            line++
          }
          const from = Math.max(start, at - 30)
          const snippet = text.slice(from, at + 90).split('\n')[0].trim()
          matches.push({ file, name: relative(process.cwd(), file), line, column: at - start + 1, at, snippet })
          if (matches.length >= limit) return
        }
      } catch { skipped++ }
    }
  }
  if (query) for (const root of roots) {
    if (cancelled() || matches.length >= limit) break
    await walk(root)
  }
  return { matches, skipped, capped: matches.length >= limit }
}
