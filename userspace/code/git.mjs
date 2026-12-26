// Pass literal path arguments directly to Git.
import { execFile } from 'node:child_process'
import { existsSync, readFileSync, realpathSync, statSync, unlinkSync, writeFileSync } from 'node:fs'
import { dirname, join, sep } from 'node:path'
import { promisify } from 'node:util'
import { hash, randomUUID } from 'node:crypto'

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

  command (...args) {
    return this.execute({}, ...args)
  }

  async execute (options, ...args) {
    // The native sequencer spawns Git again. Keep its committer identity
    // consistent with the repository, leaving replayed authors to Git.
    if (this.executable !== 'git' && ['commit', 'rebase', 'revert', 'cherry-pick', 'merge', 'pull'].includes(args[0]) &&
        !args.includes('--abort')) {
      const config = await this.command('config', '--null', '--get-regexp', '^(user|author|committer)[.](name|email)$')
      const values = new Map(config.split('\0').map(row => row.split('\n', 2)))
      for (const key of ['name', 'email']) {
        const value = values.get('committer.' + key) || values.get('user.' + key)
        if (value) options['GIT_COMMITTER_' + key.toUpperCase()] = value
        if (['commit', 'merge', 'pull', 'revert'].includes(args[0]) && !args.includes('--amend')) {
          const author = values.get('author.' + key) || values.get('user.' + key)
          if (author) options['GIT_AUTHOR_' + key.toUpperCase()] = author
        }
      }
    }
    try {
      const { stdout } = await run(this.executable, ['-c', 'core.hooksPath=/dev/null', '-c', 'commit.gpgSign=false', ...args], {
        cwd: this.root, maxBuffer: limit, encoding: 'buffer',
        env: { PATH: this.executable === 'git' ? process.env.PATH : dirname(this.executable) + ':' + process.env.PATH, HOME: process.env.HOME || '/vol/code',
          GIT_SSL_CAINFO: join(import.meta.dirname, 'git-ca.pem'),
          GIT_EDITOR: ':', ...options, GIT_TERMINAL_PROMPT: '0', GIT_LITERAL_PATHSPECS: '1', GIT_PAGER: '', LC_ALL: 'C' }
      })
      return new TextDecoder('utf8', { fatal: true, ignoreBOM: true }).decode(stdout)
    } catch (error) {
      throw new Error(String(error.stderr || '').trim() || error.message)
    }
  }

  async status () {
    const state = parseStatus(await this.command('status', '--porcelain', '-z', '-b', '--no-renames', '-uall'))
    state.operation = this.operation()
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

  operation () {
    const has = name => existsSync(join(this.root, '.git', name))
    if (has('rebase-merge')) return 'rebase'
    if (has('CHERRY_PICK_HEAD')) return 'cherry-pick'
    if (has('REVERT_HEAD')) return 'revert'
  }

  async graph () {
    const text = await this.command('log', '--topo-order', '--branches', '--remotes', 'HEAD',
      '--decorate=short', '--max-count=200', '--no-color', '-z', '--format=%H%x00%P%x00%D%x00%s', '--')
    const fields = text.split('\0')
    const entries = []
    const lanes = []
    for (let i = 0; i + 3 < fields.length; i += 4) {
      const [id, parents, refs, subject] = fields.slice(i, i + 4)
      const before = lanes.slice()
      const lane = lanes.includes(id) ? lanes.indexOf(id) : lanes.length
      const links = parents.split(' ').filter(Boolean)
      lanes.splice(lane, 1, ...links.filter(parent => !lanes.includes(parent)))
      entries.push({ id, parents: links, refs, subject, lane, before, after: lanes.slice() })
    }
    return { kind: 'graph', entries, page: 0, index: 0 }
  }

  async reviewState () {
    const [head, branch, index] = await Promise.all([this.command('rev-parse', '--verify', 'HEAD'),
      this.command('branch', '--show-current'), this.snapshot()])
    return { head: head.trim(), branch: branch.trim(), index, operation: this.operation() }
  }

  async checkReview (review, clean) {
    const current = await this.reviewState()
    if (Object.keys(current).some(k => review[k] !== current[k])) throw new Error('Branch or index changed. Review again')
    const state = await this.status()
    if (state.merge) throw new Error('Finish the merge first')
    if (clean && state.items.some(row => row.code !== '??')) throw new Error('Commit or stash tracked edits first')
    return state
  }

  async replay (review, action, entry, note = '') {
    const resume = ['continue', 'abort', 'skip'].includes(action)
    const state = await this.checkReview(review, !resume && action !== 'amend')
    if (resume !== Boolean(review.operation)) throw new Error('Check the current Git operation')
    let args
    if (resume) {
      if (action === 'continue' && state.items.some(item => item.conflict)) throw new Error('Stage the resolved files first')
      args = [review.operation, '--' + action]
    } else if (action === 'amend') {
      if (entry.id !== review.head) throw new Error('Select the current HEAD to amend')
      args = ['commit', '--amend', ...(note.trim() ? ['-m', note.trim()] : ['--no-edit'])]
    } else {
      if (!['cherry-pick', 'revert'].includes(action) || entry.parents.length > 1) throw new Error('Select a non-merge commit')
      args = [action, '--no-edit', entry.id]
    }
    return this.sequence({}, args)
  }

  async sequence (env, args) {
    try {
      await this.execute(env, ...args)
    } catch (error) {
      if (!this.operation() || !(await this.status()).items.some(item => item.conflict)) throw error
      return this.operation() + ' conflicted'
    }
    return args[0] + ' ' + (this.operation() ? 'paused' : 'complete')
  }

  async rebasePlan (onto) {
    const review = await this.reviewState()
    if (!review.branch || review.operation) throw new Error('Select a local branch with no active operation')
    await this.checkReview(review, true)
    const base = (await this.command('merge-base', review.head, onto)).trim()
    const text = await this.command('log', '--no-color', '-z', '--format=%H%x00%P%x00%s', '--max-count=51', base + '..' + review.head, '--')
    const fields = text.split('\0')
    const rows = []
    for (let i = 0; i + 2 < fields.length; i += 3) {
      const [id, parent, subject] = fields.slice(i, i + 3)
      if (parent.includes(' ')) throw new Error('Choose a linear range without merge commits')
      rows.unshift({ id, subject, action: 'pick' })
    }
    if (!rows.length || rows.length > 50) throw new Error('Choose a base below 1 to 50 commits')
    return { review, base, onto, rows, index: 0 }
  }

  async rebase (plan) {
    const { review, base, onto, rows } = plan
    await this.checkReview(review, true)
    const first = rows.find(row => row.action !== 'drop')
    if (first?.action !== 'pick') throw new Error('Start with a pick and keep at least one commit')
    const todo = rows.map(({ action, id }) => {
      if (!['pick', 'squash', 'drop'].includes(action) || !/^[a-f0-9]{40,64}$/.test(id)) throw new Error('Invalid rebase plan')
      return action + ' ' + id + '\n'
    }).join('')
    return this.sequence({ GIT_SEQUENCE_EDITOR: join(dirname(this.executable), 'sequence'), SRVR_CODE_TODO: todo },
      ['rebase', '-i', '--no-autostash', '--no-autosquash', '--no-update-refs', '--reapply-cherry-picks', '--onto', onto, base])
  }

  async history (kind, file, page = 0, anchor) {
    const stash = kind === 'stash'
    if (!stash && !anchor) anchor = (await this.command('rev-parse', '--verify', 'HEAD')).trim()
    const args = stash ? ['stash', 'list'] : ['log']
    const tail = stash ? [] : file ? ['--follow', '--name-status', anchor, '--', file] : [anchor, '--']
    const output = await this.command(...args, '--no-color', '-z', '--format=%H%x00%an%x00%as%x00%s',
      '--max-count=' + (file ? page * 50 + 51 : 51), '--skip=' + (file ? 0 : page * 50), ...tail)
    const fields = output.split('\0')
    if (fields.pop() !== '') throw new Error('Incomplete history')
    const entries = []
    // --follow needs to walk the rename chain even on later pages.
    for (let i = 0; i < fields.length;) {
      const [id, author, date, subject] = fields.slice(i, i + 4)
      i += 4
      if (!/^[a-f0-9]{40,64}$/.test(id) || subject === undefined) throw new Error('Invalid history record')
      const paths = []
      while (file && fields[i]?.startsWith('\n')) {
        const change = fields[i++].trim()
        paths.push(fields[i++])
        if (/^[RC]/.test(change)) paths.push(fields[i++])
      }
      const position = (file ? 0 : page * 50) + entries.length
      entries.push({ id, author, date, subject, paths, position, ref: stash ? 'stash@{' + position + '}' : id })
    }
    const start = file ? page * 50 : 0
    return { kind, file, page, anchor, entries: entries.slice(start, start + 50), more: entries.length > start + 50, index: 0 }
  }

  async historyPatch (list, entry) {
    const flags = ['--no-color', '--no-ext-diff', '--no-textconv', '--patch']
    if (list.kind === 'stash') return this.command('stash', 'show', '--include-untracked', ...flags, entry.id)
    return this.command('show', '--diff-merges=first-parent', ...flags, '--format=%H%n%an  %as%n%B',
      entry.id, '--', ...(list.file ? entry.paths.length ? entry.paths : [list.file] : []))
  }

  async stash (action, entry, message = '') {
    if (action === 'save') {
      const state = await this.status()
      if (state.merge || state.items.some(item => item.conflict)) throw new Error('Finish resolving conflicts first')
      if (!state.items.some(item => item.code !== '??')) throw new Error('No tracked changes to stash')
      await this.command('stash', 'push', ...(message.trim() ? ['-m', message.trim()] : []))
      return 'saved'
    }
    if (!['apply', 'pop', 'drop'].includes(action)) throw new Error('Unknown stash action')
    if ((await this.command('rev-parse', '--verify', entry.ref)).trim() !== entry.id) {
      throw new Error('Stash list changed. Reopen it before continuing')
    }
    if (action === 'drop') {
      await this.command('stash', 'drop', entry.ref)
      return 'dropped'
    }
    const state = await this.status()
    if (state.merge || state.items.some(row => row.conflict)) throw new Error('Finish resolving conflicts first')
    try {
      await this.command('stash', action, '--index', entry.ref)
    } catch (error) {
      if ((await this.status()).items.some(row => row.conflict)) return 'conflicted (stash kept)'
      throw error
    }
    return action === 'pop' ? 'popped' : 'applied'
  }

  async branches () {
    const names = (await this.command('branch', '--list', '--format=%(refname)')).split('\n')
    const current = (await this.command('branch', '--show-current')).trim()
    return { current, names: names.filter(ref => ref.startsWith('refs/heads/')).map(ref => ref.slice(11)).sort() }
  }

  async branch (action, name) {
    if (!name || name.startsWith('-') || /[\s\x00-\x1f]/.test(name)) throw new Error('Invalid branch name')
    if (action === 'create') return this.command('checkout', '-b', name)
    if (!(await this.branches()).names.includes(name)) throw new Error('Refresh the branch list')
    if (action === 'switch') return this.command('checkout', name, '--')
    if (action === 'merge') return this.command('merge', '--ff-only', 'refs/heads/' + name)
    if (action === 'delete') return this.command('branch', '-d', '--', name)
    throw new Error('Unknown branch operation')
  }

  async mergePreview (source) {
    const state = await this.status()
    const abort = source === null
    if (state.merge !== abort) throw new Error(abort ? 'No merge to abort' : 'Finish the current merge first')
    const { names, current } = await this.branches()
    if (!abort) {
      if (!current || source === current || !names.includes(source)) throw new Error('Select another local branch')
      if (state.items.some(row => row.staged || row.conflict)) throw new Error('Commit or unstage changes before merging')
    }
    const [head, tip] = (await this.command('rev-parse', 'HEAD', abort ? 'MERGE_HEAD' : 'refs/heads/' + source)).trim().split('\n')
    return { source, current, head, tip, abort, index: await this.snapshot() }
  }

  async applyMerge (preview) {
    const fresh = await this.mergePreview(preview.source)
    if (Object.keys(fresh).some(key => fresh[key] !== preview[key])) throw new Error('Merge state changed. Review again')
    if (preview.abort) {
      await this.command('merge', '--abort')
      return 'aborted'
    }
    try {
      await this.command('merge', '--no-commit', '--no-ff', '--no-autostash', '--no-edit', 'refs/heads/' + preview.source)
    } catch (error) {
      // Git returns nonzero for a successful merge that needs user decisions.
      const state = await this.status()
      if (!state.merge || !state.items.some(row => row.conflict)) throw error
      return 'conflicted'
    }
    return (await this.status()).merge ? 'ready to commit' : 'already up to date'
  }

  async destination () {
    const url = (await this.command('config', '--local', '--get', 'remote.origin.url')).trim()
    if (!/^https:\/\/[a-zA-Z0-9._:-]+\/[a-zA-Z0-9._/-]+$/.test(url)) throw new Error('Configure a plain HTTPS origin')
    const branch = (await this.command('branch', '--show-current')).trim()
    if (!/^[a-zA-Z0-9_][a-zA-Z0-9_./-]*$/.test(branch)) throw new Error('Select a supported local branch')
    const head = (await this.command('rev-parse', 'HEAD')).trim()
    return { url, branch, head, authenticated: this.authUrl === url }
  }

  async remote (action, target) {
    const { url, branch, head, authenticated } = await this.destination()
    if (authenticated !== target.authenticated || url !== target.url || branch !== target.branch || head !== target.head) throw new Error('Branch or origin changed. Review again')
    if (action === 'authenticate') {
      if (!authenticated && !existsSync('/auth/sdk/remote')) throw new Error('No credential device attached')
      this.authUrl = authenticated ? null : url
      return
    }
    if (!['fetch', 'pull', 'push', 'publish'].includes(action)) throw new Error('Unknown remote operation')
    const auth = authenticated ? { SRVR_GIT_CREDENTIAL_FILE: '/auth/sdk/remote' } : {}
    const args = action === 'publish' ? ['push', '--create-only'] : action === 'pull' ? ['pull', '--ff-only'] : [action]
    return this.execute(auth, ...args, 'origin', branch)
  }

  async hunks (item, staged) {
    if ((staged ? item.code[0] : item.code[1]) !== 'M' || item.conflict) throw new Error('Select a modified text file')
    // Reverse the staged diff so both directions apply forward to the index.
    const patch = await this.command('diff', '--no-color', '--no-ext-diff', '--no-textconv', '--no-renames',
      '--src-prefix=a/', '--dst-prefix=b/', '--unified=0', ...(staged ? ['--cached', '-R'] : []), '--', item.path)
    return { ...parsePatch(patch), patch, staged, item }
  }

  async applyHunk (plan, index) {
    const { patch, staged, item, hunks } = plan
    if ((await this.hunks(item, staged)).patch !== patch) throw new Error('Diff changed. Refresh before applying')
    const file = join(this.root, '.git', 'code-' + randomUUID() + '.patch')
    writeFileSync(file, plan.header + hunks[index].body, { flag: 'wx', mode: 0o600 })
    try {
      await this.command('apply', '--cached', '--unidiff-zero', '--whitespace=nowarn', file)
    } finally { unlinkSync(file) }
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

// Keep Git's quoted paths and no-newline records verbatim. Rebase the
// destination line onto the original index when skipping earlier hunks.
export function parsePatch (patch) {
  const [header, ...parts] = patch.split(/(?=^@@ )/m)
  if (!parts.length || !/^index [a-f0-9]+\.\.[a-f0-9]+ 100(644|755)$/m.test(header) ||
      !/^--- /m.test(header) || !/^\+\+\+ /m.test(header)) throw new Error('No regular text hunks')
  const hunks = parts.map(part => {
    const range = /^@@ -(\d+)(?:,(\d+))? \+\d+(?:,(\d+))? @@/.exec(part)
    if (!range) throw new Error('Invalid Git hunk')
    const start = Number(range[1])
    const oldCount = Number(range[2] ?? 1)
    const newCount = Number(range[3] ?? 1)
    const dest = start + (oldCount ? 0 : 1) - (newCount ? 0 : 1)
    const body = part.replace(range[0], '@@ -' + start + ',' + oldCount + ' +' + dest + ',' + newCount + ' @@')
    return { start, body, lines: part.slice(0, -1).split('\n') }
  })
  return { header, hunks }
}
