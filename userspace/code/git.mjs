// Local, file-level operations. Pass literal path arguments directly to Git.
import { execFile } from 'node:child_process'
import { existsSync, readFileSync, realpathSync, statSync } from 'node:fs'
import { dirname, join, sep } from 'node:path'
import { promisify } from 'node:util'
import { hash } from 'node:crypto'

const run = promisify(execFile)
const limit = 2 * 1024 * 1024

export function repository (file, workspace) {
  for (let dir = dirname(file); dir === workspace || dir.startsWith(workspace + sep); dir = dirname(dir)) {
    if (existsSync(join(dir, '.git'))) return dir
    if (dir === workspace) break
  }
}

export function parseStatus (text) {
  const [header, ...records] = text.split('\0')
  if (!header.startsWith('## ')) throw new Error('Missing Git branch')
  const items = records.filter(Boolean).map(record => {
    const code = record.slice(0, 2)
    const path = record.slice(3)
    if (record[2] !== ' ' || !path || path.split('/').some(s => !s || s === '.' || s === '..') ||
        /[\x00-\x1f]/.test(path)) throw new Error('Unsupported Git path')
    const conflict = /U|AA|DD/.test(code)
    return { code, path, conflict, staged: !conflict && !' ?'.includes(code[0]) }
  })
  return { branch: header.slice(3), items }
}

export class Git {
  constructor (root, executable = join(import.meta.dirname, 'git')) {
    this.root = root
    this.executable = executable
  }

  async command (...args) {
    try {
      const { stdout } = await run(this.executable, ['-c', 'core.hooksPath=/dev/null', '-c', 'commit.gpgSign=false', ...args], {
        cwd: this.root, maxBuffer: limit, encoding: 'buffer',
        env: { PATH: process.env.PATH, HOME: process.env.HOME || '/vol/code',
          GIT_TERMINAL_PROMPT: '0', GIT_LITERAL_PATHSPECS: '1', GIT_PAGER: '', LC_ALL: 'C' }
      })
      return new TextDecoder('utf8', { fatal: true, ignoreBOM: true }).decode(stdout)
    } catch (error) {
      throw new Error(String(error.stderr || '').trim() || error.message)
    }
  }

  async status () {
    const state = parseStatus(await this.command('status', '--porcelain', '-z', '-b', '--no-renames', '-uall'))
    state.merge = existsSync(join(this.root, '.git/MERGE_HEAD'))
    return state
  }

  async stage (item) {
    const path = join(this.root, item.path)
    if (item.conflict && existsSync(path)) {
      if (realpathSync(path) !== path || statSync(path).size > limit) throw new Error('Unsupported conflict file')
      if (/^(<{7,}|={7,}|>{7,})( |$)/m.test(readFileSync(path, 'utf8'))) throw new Error('Resolve conflict markers before staging')
    }
    await this.command('add', '-A', '--', item.path)
  }

  async unstage (item) {
    if (!item.staged) throw new Error('Select a staged change')
    if (item.code[0] === 'A') await this.command('rm', '--cached', '--', item.path)
    else await this.command('reset', '-q', 'HEAD', '--', item.path)
  }

  async stages (item) {
    const listing = await this.command('ls-files', '-u', '-z', '--', item.path)
    const ids = []
    for (const entry of listing.split('\0').filter(Boolean)) {
      const match = /^100(?:644|755) ([a-f0-9]+) ([123])\t/.exec(entry)
      if (!match) throw new Error('Only regular text conflicts are supported')
      ids[Number(match[2])] = match[1]
    }
    if (!ids[2] || !ids[3]) throw new Error('Select a conflict with both file versions')
    const blob = async id => {
      const text = id ? await this.command('cat-file', 'blob', id) : ''
      if (text.includes('\0')) throw new Error('Cannot merge binary files')
      return text
    }
    const [base, ours, theirs] = await Promise.all([blob(ids[1]), blob(ids[2]), blob(ids[3])])
    return { base, ours, theirs, listing }
  }

  async snapshot () {
    return hash('sha256', await this.command('ls-files', '--stage', '-z'))
  }

  async commit (message, snapshot) {
    if (!message.trim()) throw new Error('Enter a commit message')
    if (await this.snapshot() !== snapshot) throw new Error('Index changed. Refresh and review before committing')
    await this.command('commit', '-m', message.trim())
    return (await this.command('rev-parse', '--short', 'HEAD')).trim()
  }
}
