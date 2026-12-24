import { readdirSync } from 'node:fs'
import { basename, dirname, join } from 'node:path'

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
        .filter(d => (d.isDirectory() || d.isFile()) && !['.git', 'dist', 'node_modules'].includes(d.name))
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
