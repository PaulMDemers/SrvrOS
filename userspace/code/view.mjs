import { relative } from 'node:path'
import { geometry } from './tools.mjs'
// SrvrUI mono atlas has a 10px advance. Offsets from both servers are UTF-16.
const ink = 0xe2e9f3
const dim = 0x94a6bf
const teal = 0x59e0c2
const line = 0x293549
const panel = 0x141e30
const blue = 0x8bc3ff
const gold = 0xffc883
const red = 0xff808e
const violet = 0xc3a2ff
const danger = issue => issue.severity === 1 ? red : gold
const tokens = /\/\/.*|['"][^'"]*['"]|<\/?[\w.-]+|\b(?:import|export|from|const|let|var|return|function|default|if|else|async|await|interface|type|class|new|true|false|null)\b|\b(?:number|boolean|string|void|[A-Z]\w*)\b|\b\d+\b|[\w$]+(?=\()|[{}()[\]]/g

const webTokens = /<!--.*?-->|\/\*.*?\*\/|"(?:\\.|[^"\\])*"|'[^']*'|<\/?[\w.-]+|[\w:@.-]+(?==)|[\w-]+(?=\s*:)|#[\da-fA-F]{3,8}\b|\b(?:true|false|null|const|import|from|export|return|let|function)\b|-?\d+(?:\.\d+)?(?:px|rem|em|%)?|[{}()[\]]/g

function layout ({ width, height, docs, active, project }) {
  const side = width >= 850 || project.focus ? 228 : 0
  const count = Math.max(1, Math.floor((width - side) / 164))
  const start = Math.max(0, docs.indexOf(active) - count + 1)
  const tabs = docs.slice(start, start + count)
  const tabWidth = Math.min(204, Math.floor((width - side) / tabs.length))
  return { side, tabs, tabWidth, visible: Math.floor((height - 216) / 26) }
}

export function view (ui) {
  const { width: w, height: h, docs, active: doc, status, popup, online, search, pointer, dev, project } = ui
  const { side, tabs, tabWidth, visible } = layout(ui)
  const debug = ui.debug
  const paused = debug?.pause
  const x = side + 74
  const bottom = ui.panel ? geometry(w, h).top : h - 158
  const rows = Math.floor((bottom - 100) / 23)
  const cols = Math.floor((w - x - 26) / 10)
  const commands = []
  const rect = (x, y, width, height, color) =>
    commands.push(['R', color, x, y, width, height].join(' '))
  const text = (x, y, value, color = ink, font = 0) => {
    const clean = String(value).replace(/[\x00-\x1f]/g, ' ').slice(0, 360)
    if (clean) commands.push(['T', color, x, y, font, clean].join(' '))
  }
  const label = (x, y, value, color = ink) => text(x, y, value, color, 1)
  if (w < 650 || h < 400) {
    rect(0, 0, w, h, panel)
    label(14, 14, 'Enlarge to 650 x 400 to edit', teal)
    label(14, 48, status)
    return commands.join('\n') + '\nP\n'
  }
  if (ui.git && !ui.review) {
    const { branch, items, index, busy, error, message, merge } = ui.git
    const rows = Math.max(1, Math.floor((h - 246) / 30))
    const start = Math.max(0, index - rows + 2)
    rect(0, 0, w, h, 0x0e1625)
    rect(0, 0, w, 56, 0x1c2940)
    label(22, 17, 'SOURCE CONTROL     /     ' + (branch || 'Git'), ink)
    label(w - 280, 17, busy ? 'Working...' : merge ? 'MERGE IN PROGRESS' : items.length + (items.length === 1 ? ' changed file' : ' changed files'), merge ? gold : teal)
    const { menu } = ui.git
    if (menu) {
      const { names, current, plan, target, action, index: selected } = menu
      const cols = Math.floor((w - 54) / 10)
      let hint
      if (menu.rebase) {
        const plan = menu.rebase
        label(22, 75, 'INTERACTIVE REBASE     /     ' + plan.review.branch + '     onto   ' + plan.onto.slice(0, 10), gold)
        const first = Math.max(0, plan.index - rows + 1)
        plan.rows.slice(first, first + rows).forEach((row, i) => {
          const y = 108 + i * 30
          if (plan.index === first + i) rect(12, y, w - 24, 30, 0x284665)
          text(22, y + 4, row.action, row.action === 'drop' ? red : row.action === 'squash' ? gold : teal)
          text(132, y + 4, row.id.slice(0, 9), dim)
          text(252, y + 4, row.subject.slice(0, cols - 24))
        })
        hint = plan.confirm ? 'Rewrite this branch with the displayed plan? Dropped commits will be omitted.' :
          'Arrows  Select    K / J  Move up / down    P  Pick    S  Squash    D  Drop    Enter  Review'
      } else if (menu.step) {
        label(22, 82, menu.review.operation.toUpperCase() + '     /     ' + menu.step, gold)
        text(22, 129, 'HEAD   ' + menu.review.head)
        hint = menu.step === 'continue' ? 'Continue with the staged resolution?' :
          'Discard current conflict resolutions and ' + menu.step + '?'
      } else if (menu.entries) {
        const { kind, file, entries, lines, pending, page, more } = menu
        const stash = kind === 'stash'
        const graph = kind === 'graph'
        const title = graph ? 'BRANCH GRAPH     /     Local and origin' : stash ? 'STASHES' : file ? 'FILE HISTORY     /     ' + file : 'COMMIT HISTORY'
        const entry = entries[selected]
        label(22, 75, title.slice(0, cols - 20), gold)
        text(w - 198, 75, lines ? 'READ ONLY' : 'Page ' + (page + 1) + (more ? '   PgDn >' : ''), dim)
        if (lines) {
          const count = Math.max(1, Math.floor((h - 242) / 23))
          lines.slice(menu.top, menu.top + count).forEach((line, i) => {
            const y = 113 + i * 23
            if (/^[+-]/.test(line)) rect(12, y, w - 24, 23, line[0] === '+' ? 0x133c3b : 0x492937)
            text(22, y, line.replace(/\t/g, '    ').slice(menu.offset, menu.offset + cols), line[0] === '@' ? violet : ink)
          })
          hint = 'Arrows   Scroll      PgUp / PgDn   Page      Home / End   Jump'
        } else {
          const first = Math.max(0, selected - rows + 1)
          if (!entries.length) label(22, 119, stash ? 'No stashes yet. Press N to save tracked changes.' : 'No commits for this file', dim)
          entries.slice(first, first + rows).forEach((row, i) => {
            const y = 108 + i * 30
            if (selected === first + i) rect(12, y, w - 24, 30, 0x284665)
            if (graph) {
              const palette = [teal, violet, gold, blue, red]
              const x = lane => 31 + lane * 16
              const edge = (from, to) => {
                if (to < 0 || to > 9 || from > 9) return
                const color = palette[to % palette.length]
                rect(x(from), y + 15, 2, 8, color)
                rect(x(Math.min(from, to)), y + 22, 2 + 16 * Math.abs(from - to), 2, color)
                rect(x(to), y + 22, 2, 8, color)
              }
              row.before.slice(0, 10).forEach((id, lane) => {
                rect(x(lane), y, 2, 16, palette[lane % palette.length])
                if (id !== row.id) edge(lane, row.after.indexOf(id))
              })
              for (const parent of row.parents) edge(row.lane, row.after.indexOf(parent))
              if (row.lane < 10) rect(x(row.lane) - 4, y + 10, 10, 10, palette[row.lane % palette.length])
              text(204, y + 4, row.id.slice(0, 8), dim)
              const refs = row.refs.slice(0, Math.min(34, cols - 46))
              text(308, y + 4, refs, gold)
              text(308 + (refs ? refs.length + 2 : 0) * 10, y + 4, row.subject.slice(0, cols - 31 - refs.length))
              return
            }
            text(22, y + 4, stash ? row.ref : row.id.slice(0, 9), teal)
            text(161, y + 4, row.date, dim)
            text(286, y + 4, row.author.slice(0, 16), violet)
            text(469, y + 4, row.subject.slice(0, cols - 45))
          })
          hint = stash ? 'N   Save    Enter   Preview    A   Apply    P   Pop    Delete   Drop    PgUp / PgDn   Page'
            : 'Up / Down   Select      Enter   Show patch      PgUp / PgDn   Page'
          if (graph) hint = 'Enter  Patch    C  Cherry-pick    R  Revert    A  Amend HEAD    I  Rebase onto selection'
          if (pending === 'amend') hint = 'Amend HEAD with index (blank keeps message)   ' + menu.note.slice(-(cols - 50)) + '|'
          else if (graph && pending) hint = pending + '   ' + entry.id.slice(0, 10) + '   ' + entry.subject
          else if (pending === 'save') hint = 'Save tracked changes   ' + menu.note.slice(-(cols - 28)) + '|'
          else if (pending) hint = pending === 'drop' ? 'Permanently drop ' + entry.ref + '  ' + entry.id.slice(0, 12) + '?' :
            (pending === 'pop' ? 'Restore and remove on success' : 'Restore and keep stash') + '     ' + entry.ref + ' including staged changes?'
        }
      } else if (menu.merge) {
        const { abort, source, current, head, tip } = menu.merge
        label(22, 81, abort ? 'ABORT MERGE' : 'MERGE INTO   /   ' + current, abort ? red : gold)
        text(22, 127, 'Current    ' + head)
        text(22, 158, 'Incoming   ' + tip, teal)
        if (!abort) text(22, 190, 'Branch     ' + source)
        hint = abort ? 'Discard merge resolutions and reset the index? Staged changes may be lost.' :
          'Merge without committing? Review the index and resolve conflicts before committing.'
      } else if (names) {
        label(22, 75, 'LOCAL BRANCHES', dim)
        const first = Math.max(0, selected - rows + 1)
        names.slice(first, first + rows).forEach((name, i) => {
          const y = 108 + i * 30
          if (selected === first + i) rect(12, y, w - 24, 30, 0x284665)
          text(22, y + 4, (name === current ? '*  ' : '   ') + name, name === current ? teal : ink)
        })
        hint = menu.name !== undefined ? 'New branch   ' + menu.name + '|' : menu.remove
          ? 'Delete merged branch ' + names[selected] + '?' : 'Arrows   Select    Enter   Switch    N   New    M   Fast-forward    G   Merge    Delete   Remove'
      } else if (plan) {
        const hunk = plan.hunks[selected]
        label(22, 75, (plan.staged ? 'UNSTAGE' : 'STAGE') + '     Hunk ' + (selected + 1) + ' of ' + plan.hunks.length + '     /     ' + plan.item.path, gold)
        const count = Math.max(1, Math.floor((h - 242) / 23))
        hunk.lines.slice(menu.top, menu.top + count).forEach((line, i) => {
          const y = 113 + i * 23
          if (/^[+-]/.test(line)) rect(12, y, w - 24, 23, line[0] === '+' ? 0x133c3b : 0x492937)
          text(22, y, line.slice(menu.offset, menu.offset + cols), line[0] === '@' ? violet : ink)
        })
        hint = 'Up / Down   Hunk     PgUp / PgDn   Lines     Left / Right   Scroll     Enter   ' + (plan.staged ? 'Unstage' : 'Stage')
      } else {
        label(22, 81, action.toUpperCase() + '     /     origin/' + target.branch, gold)
        text(22, 118, 'Local HEAD   ' + target.head, ink)
        for (let i = 0; i < target.url.length; i += cols) text(22, 155 + 23 * (i / cols), target.url.slice(i, i + cols), teal)
        text(22, h - 166, target.authenticated ? 'Credential enabled for this URL' : 'Anonymous HTTPS', dim)
        hint = action === 'authenticate' ? target.authenticated ? 'Disable credentials?' : 'Use the mounted credential for this exact URL until the panel closes?' :
          action === 'publish' ? 'Create this remote branch and send its history? Existing branches are refused.' :
          action === 'push' ? 'Publish this commit and its history to the existing remote branch?' :
          action === 'pull' ? 'Fast-forward the current branch and update files?' : 'Update the remote tracking branch?'
      }
      rect(0, h - 123, w, 123, panel)
      label(22, h - 111, busy ? 'Working...' : error || status, error ? red : teal)
      text(22, h - 75, hint)
      label(22, h - 38, (target || menu.step || menu.rebase?.confirm || menu.pending || menu.merge || menu.remove || menu.name !== undefined ? 'Enter   Confirm      ' : '') + 'Esc   Back', dim)
      return commands.join('\n') + '\nP\n'
    }
    label(22, 69, ui.git.operation ? ui.git.operation.toUpperCase() + '     X  Continue     Z  Skip     A  Abort' :
      'G  Branch graph      K  Credentials ' + (ui.git.client.authUrl ? '(on)' : '(off)') + '      O  Publish new branch', teal)
    label(22, 100, 'INDEX', dim)
    label(122, 100, 'WORKTREE', dim)
    label(256, 100, 'PATH', dim)
    if (!items.length && !busy && !error) label(22, 145, 'Working tree clean', teal)
    items.slice(start, start + rows - 1).forEach(({ path, code, conflict }, i) => {
      const y = 135 + i * 30
      if (index === i + start) rect(12, y, w - 24, 30, 0x284665)
      if (conflict) label(22, y + 5, 'CONFLICT    Enter', red)
      else {
        text(38, y + 4, code[0], teal)
        text(150, y + 4, code[1], gold)
      }
      text(256, y + 4, path.slice(-Math.floor((w - 280) / 10)))
    })
    rect(0, h - 123, w, 123, panel)
    if (error) label(22, h - 111, error.slice(0, Math.floor((w - 48) / 9)), red)
    else if (message !== undefined) text(22, h - 111, 'Message   ' + message.slice(-Math.floor((w - 180) / 10)) + '|', teal)
    else label(22, h - 111, status, teal)
    label(22, h - 85, message !== undefined ? 'Enter   Commit staged changes     Esc   Cancel' :
      'S   Stage      U   Unstage      C   Commit      R   Refresh      Enter   Open / resolve', ink)
    label(22, h - 58, 'D   Working diff      I   Staged diff      H   Stage hunk      J   Unstage hunk      Up / Down   Select', dim)
    label(22, h - 31, 'B  Branches    F  Fetch    L  Pull    P  Push    T  Stashes    V  History    Y  File history    ' + (merge ? 'A  Abort merge' : 'Esc  Close'), dim)
    return commands.join('\n') + '\nP\n'
  }
  if (ui.review) {
    const { git, diff, chunks, doc, conflicts, index, top, offset, warning, base } = ui.review
    const split = Math.floor(w / 2)
    const cols = Math.floor((split - 84) / 10)
    const rows = Math.floor((h - 185) / 23)
    const remaining = conflicts.filter(item => !item.choice).length
    const current = conflicts[index]
    rect(0, 0, w, h, 0x0e1625)
    rect(0, 0, w, 48, 0x1c2940)
    label(18, 13, (git ? 'GIT MERGE' : diff || 'COMPARE') + '     /     ' + doc.base.slice(0, 30), ink)
    label(w - 285, 13, diff ? 'Read only' : current ? 'Conflict ' + (index + 1) + ' of ' + conflicts.length + '      ' + remaining + ' unresolved' : 'No overlapping edits', remaining ? gold : teal)
    rect(0, 48, w, 39, panel)
    label(18, 57, diff ? diff === 'Staged' ? 'HEAD' : 'INDEX' : git ? base ? 'BASE     Stage 1' : 'OURS     Stage 2' : base ? 'BASE     Last saved' : 'LOCAL     Editor buffer', base ? violet : gold)
    label(split + 18, 57, git ? 'THEIRS     Stage 3' : diff === 'Staged' ? 'INDEX' : 'DISK     Current file', teal)
    for (const chunk of chunks) {
      if (chunk.row >= top + rows) break
      if (chunk.row + chunk.height <= top) continue
      const conflict = chunk.kind === 'conflict'
      for (let i = Math.max(0, top - chunk.row); i < chunk.height && i + chunk.row < top + rows; i++) {
        const y = 90 + (chunk.row + i - top) * 23
        for (const side of [0, 1]) {
          const x = side * split
          const source = (side ? chunk.theirs : base ? chunk.prior : chunk.ours)[i]
          const changed = conflict || chunk.kind === (side ? 'disk' : 'local') || chunk.kind === 'both'
          if (changed) rect(x, y, split, 23, conflict && !chunk.choice ? 0x492937 : side ? 0x133c3b : 0x403625)
          if (chunk === current) rect(x, y, 4, 23, chunk.choice ? teal : red)
          if (source === undefined) continue
          const number = side ? chunk.right + i : base ? chunk.start + i : chunk.left + i
          text(x + 9, y, String(number).padStart(4), changed ? side ? teal : gold : dim)
          text(x + 62, y, source.replace(/\t/g, '  ').slice(offset, offset + cols), ink)
        }
      }
    }
    rect(split - 1, 48, 2, h - 139, line)
    rect(0, h - 91, w, 91, 0x1c2940)
    label(18, h - 82, diff ? 'Read only     Arrows   Scroll     Esc   Back to Git' : warning || (current ? 'Choice   ' + (current.label || 'pending') + (git ? '      1   Ours      2   Theirs' : '      1   Local      2   Disk') + '      3   Both      4   Base      Tab   Next conflict' : 'Independent edits combine automatically'), warning ? red : gold)
    if (!diff) label(18, h - 54, 'B   ' + (base ? git ? 'Show ours' : 'Show local' : 'Show base') + '       Arrows   Scroll       Enter   Apply to editor       Esc   Cancel', ink)
    if (!diff) label(18, h - 26, git ? 'Ctrl S to save after review. Stage the resolved file with Ctrl Shift G, then S.' : 'Ctrl S saves after review. The disk stays unchanged until then.', dim)
    return commands.join('\n') + '\nP\n'
  }
  const lines = doc.text.split('\n')
  const { line: row, character: col } = doc.position()
  const top = doc.top = Math.max(0, Math.min(row, Math.max(doc.top, row - rows + 1)))
  const left = doc.left = Math.max(0, Math.min(col, Math.max(doc.left, col - cols + 1)))
  rect(0, 0, w, h, 0x0e1625)
  rect(0, 0, w, 48, 0x1c2940)
  rect(18, 10, 30, 28, teal)
  text(23, 13, '<>', 0x0d2330)
  text(60, 10, 'Srvr Code', ink, 2)
  label(238, 13, (search === null ? doc.name : 'Find   ' + search + '|').slice(0, Math.floor((w - (w >= 950 ? 658 : 470)) / 10)), search === null ? dim : teal)
  const thread = debug?.label || (debug?.target?.remoteRoot ? 'Remote' : '')
  const state = paused ? 'PAUSED' : debug?.target ? 'NODE DEBUG' : debug?.ws ? 'DEBUGGING' : 'Ctrl G   Node'
  if (w >= 950) label(w - 406, 13, thread ? thread + (paused ? ' PAUSED' : '') : state, paused ? gold : debug?.ws ? teal : dim)
  const modes = doc.web ? [doc.web === 'vue' ? 'Vue SFC' : doc.web.toUpperCase()] : ui.compact ? ['TypeScript'] : ['TypeScript', 'Oxlint']
  for (const [i, name] of modes.entries()) {
    const sx = w - 230 + 131 * i
    rect(sx, 21, 7, 7, online ? teal : gold)
    label(sx + 16, 13, name)
  }
  if (side) {
    rect(0, 48, side, h - 48, panel)
    rect(side - 1, 48, 1, h - 48, line)
    label(15, 59, 'PROJECTS', project.focus ? teal : dim)
    label(157, 59, 'Ctrl B', dim)
    project.top = Math.max(0, Math.min(project.index, Math.max(project.top, project.index - visible + 1)))
    project.entries.slice(project.top, project.top + visible).forEach((entry, i) => {
      const y = 92 + i * 26
      const selected = project.focus && entry === project.current
      const active = doc.path === entry.path
      const indent = 12 + Math.min(5, entry.depth) * 13
      if (selected || active) {
        rect(0, y - 2, side - 1, 26, selected ? 0x27506a : 0x21334b)
        rect(0, y - 2, 3, 26, teal)
      }
      const dirty = docs.some(d => d.path === entry.path && d.dirty)
      text(indent, y, entry.directory ? (entry.open ? '-' : '>') : dirty ? '*' : '', dirty ? gold : blue)
      label(indent + 17, y, entry.name.slice(0, Math.floor((side - indent - 20) / 10)),
        active ? teal : entry.directory ? blue : ink)
    })
    rect(12, h - 123, side - 24, 1, line)
    if (debug?.settings) label(15, h - 111, 'Ctrl X   Exceptions ' + debug.settings.exceptions, debug.settings.exceptions === 'none' ? dim : gold)
    label(15, h - 86, dev || 'F5   Start Vite', dev ? teal : dim)
    label(15, h - 61, 'F6   Next tab', dim)
  }
  rect(side, 48, w - side, 42, panel)
  rect(side, 88, w - side, 2, line)
  tabs.forEach((d, i) => {
    const tx = side + i * tabWidth
    const selected = doc === d
    if (selected) {
      rect(tx, 48, tabWidth, 42, 0x0e1625)
      rect(tx, 48, tabWidth, 3, teal)
    }
    rect(tx + tabWidth - 1, 51, 1, 37, line)
    text(tx + 12, 59, d.base.slice(0, Math.floor((tabWidth - 50) / 10)), selected ? ink : dim)
    text(tx + tabWidth - 26, 59, d.external ? '!' : d.dirty ? '*' : 'x', d.external ? red : d.dirty ? gold : dim)
  })
  for (let i = top; i < top + rows && i < lines.length; ++i) {
    const y = 99 + (i - top) * 23
    if (row === i) rect(side, y, w - side, 23, 0x1a2a41)
    if (paused?.frame && paused.frame.file === doc.path && paused.frame.pos.line === i) {
      rect(side, y, w - side, 23, 0x473b25)
      text(side + 55, y, '>', gold)
    }
    if (debug?.has(doc.path, i)) {
      const { kind, disabled } = debug.point(doc.path, i)
      rect(side + 3, y + 6, 11, 11, disabled ? dim : kind === 'Logpoint' ? teal : kind === 'Condition' ? gold : red)
      if (!debug.bound(doc.path, i)) rect(side + 5, y + 8, 7, 7, panel)
    }
    text(side + 12, y, String(i + 1).padStart(4), i === row ? teal : 0x7488a6)
    const source = lines[i].slice(left, left + cols).replace(/\t/g, ' ')
    let start = 0
    for (const { index, 0: word } of source.matchAll(doc.web ? webTokens : tokens)) {
      text(x + start * 10, y, source.slice(start, index))
      const color = /^(\/\/|\/\*|<!--)/.test(word) ? dim : /^['"]/.test(word) ? teal
        : /^\d|[{}()[\]]/.test(word) ? gold : /^<|^[A-Z]|^(number|string|boolean|void)$/.test(word) ? blue
          : source[index + word.length] === '(' ? 0x8ed6fa : violet
      text(x + index * 10, y, word, color)
      start = index + word.length
    }
    text(x + start * 10, y, source.slice(start))
    for (const issue of doc.issues) {
      const { start, end } = issue.range
      if (start.line !== i) continue
      rect(side + 4, y + 7, 5, 8, danger(issue))
      const a = Math.max(start.character - left, 0)
      const b = Math.min(cols, end.line === i ? end.character - left : cols)
      if (b > a) rect(x + a * 10, y + 20, (b - a) * 10, 2, danger(issue))
    }
  }
  const cx = x + (col - left) * 10
  const cy = 99 + (row - top) * 23
  if (!ui.panel) rect(cx, cy + 1, 2, 20, teal)
  rect(w - 8, 98 + Math.floor((bottom - 142) * top / lines.length), 4, 32, dim)
  if (!ui.panel) {
    rect(side, bottom, w - side, 126, panel)
    rect(side, bottom, w - side, 1, line)
    label(side + 20, bottom + 8, 'PROBLEMS   ' + doc.issues.length, doc.issues.length ? gold : teal)
    label(side + 172, bottom + 8, status, ink)
    for (const [i, issue] of doc.issues.slice(0, 3).entries()) {
      const y = bottom + 38 + i * 26
      const start = issue.range.start
      text(side + 20, y, (start.line + 1) + ':' + (start.character + 1), dim)
      const tag = issue.tag.replace(/^Oxlint eslint\((.*)\)$/, 'Oxlint $1')
      label(side + 96, y, tag.length > 24 ? tag.slice(0, 21) + '...' : tag, danger(issue))
      label(side + 346, y, issue.message.split('\n')[0])
    }
    if (!doc.issues.length) label(side + 20, bottom + 44, !doc.language ? 'Plain text' : doc.checked ? 'No issues found' : 'Checking document...', dim)
    rect(0, h - 34, w, 34, 0x184a50)
    label(16, h - 28, w < 900 ? 'Ctrl S   Save      Ctrl B   Browse      Ctrl W   Close' :
      'Ctrl S   Save     Ctrl N   Compare     Ctrl P   Search     F4   Terminal     F7   npm scripts     Ctrl Shift G   Git', 0xd6fff7)
    text(w - 160, h - 28, 'Ln ' + (row + 1) + '  Col ' + (col + 1), 0xd6fff7)
  } else if (paused) {
    const { top, rows } = geometry(w, h)
    const split = Math.floor(w * .41)
    rect(0, top, w, h - top, 0x101a2a)
    rect(0, top, w, 36, 0x233149)
    rect(split, top, 1, h - top, line)
    label(18, top + 7, 'CALL STACK   ' + paused.frames.length + (debug.target ? '    ' + (debug.label || 'Main') + '   Ctrl L' : ''), gold)
    label(split + 16, top + 7, 'VARIABLES   ' + paused.vars.length + '     WATCH   ' + (debug.settings?.watches.length ?? 0), teal)
    if (w > 900 && debug.settings) label(w - 240, top + 7, 'Ctrl X   Exceptions ' + debug.settings.exceptions, debug.settings.exceptions === 'none' ? dim : gold)
    if (!paused.frames.length) label(18, top + 45, 'Outside project code', dim)
    const start = Math.max(0, paused.index - rows + 1)
    paused.frames.slice(start, start + rows).forEach((frame, i) => {
      const y = top + 42 + 22 * i
      const active = paused.index === start + i
      if (active) rect(0, y, split, 22, 0x493e26)
      const loc = frame.file.split('/').at(-1) + ':' + (frame.pos.line + 1)
      text(16, y, frame.name.slice(0, Math.max(6, Math.floor(split / 10) - 21)), active ? gold : ink)
      text(split - 182, y, loc.slice(-17), dim)
    })
    const first = Math.max(0, (paused.selected || 0) - rows + 1)
    paused.vars.slice(first, first + rows).forEach((item, i) => {
      const y = top + 42 + 22 * i
      if (paused.selected === first + i) rect(split + 1, y, w - split - 1, 22, 0x223652)
      const indent = (item.depth || 0) * 12
      text(split + 12 + indent, y, (item.id ? (item.children ? '- ' : '> ') : '  ') + item.name.slice(0, 18 - Math.ceil(indent / 10)), item.watch ? gold : blue)
      text(split + 230, y, item.value.slice(0, Math.max(4, Math.floor((w - split - 343) / 10))), item.id ? dim : teal)
      if (item.parent) text(w - 100, y, item.writable ? 'field V' : 'readonly', dim)
      else if (item.scope) text(w - 100, y, item.scope + (item.scopeNumber !== undefined ? ' V' : ''), dim)
    })
    rect(0, h - 34, w, 34, 0x654e24)
    label(16, h - 28, /^(Property |Properties |Variable |Edit failed|Read only|Inspect failed|Evaluation failed|Result |Debugger\.)/.test(status) ? status :
      paused.exception ? 'X   Inspect     C   Console     S   Stack     Ctrl R   Continue      ' + paused.exception :
      'C   Console    V   Edit    S   Stack    Ctrl E   Evaluate    Enter   Expand    Ctrl R   Continue    Ctrl J   Step over    F11   Step into')
  } else {
    const pane = ui.panel
    const { columns, rows, top } = geometry(w, h)
    const title = pane.kind === 'search' ? 'SEARCH' : pane.kind === 'scripts' ? 'NPM SCRIPTS' : pane.title
    rect(0, top, w, h - top - 34, 0x0a111d)
    rect(0, top, w, 36, 0x1c2940)
    rect(0, top, 4, 36, teal)
    label(18, top + 7, title.slice(0, 25), teal)
    if (pane.kind === 'search') {
      text(115, top + 7, pane.query.slice(-Math.floor((w - 435) / 10)) + '|')
      label(w - 280, top + 7, pane.info, dim)
    } else {
      label(270, top + 7, pane.project, dim)
      const state = pane.kind === 'sources' ? 'Enter   Open' : pane.items ? 'Enter   Run' : pane.scroll ? 'History  +' + pane.scroll : pane.result || 'Running'
      label(w - 194, top + 7, state, pane.result && !['Watching', 'exit 0'].includes(pane.result) ? red : teal)
    }
    text(w - 34, top + 7, 'x', dim)
    if (pane.items) {
      const first = Math.max(0, pane.index - rows + 1)
      if (!pane.items.length && pane.kind === 'scripts') label(18, top + 45, 'No scripts in package.json', dim)
      pane.items.slice(first, first + rows).forEach((item, i) => {
        const y = top + 42 + 22 * i
        const selected = first + i === pane.index
        const split = Math.min(45, Math.floor(columns * .48))
        const name = pane.kind === 'search' ? item.name + ':' + item.line + ':' + item.column : item.name
        if (selected) rect(0, y, w, 22, 0x254363)
        text(18, y, name.slice(-split), selected ? teal : blue)
        text(30 + split * 10, y, (item.snippet ?? item.command).slice(0, columns - split - 2), selected ? ink : dim)
      })
    } else {
      pane.lines.slice(0, rows).forEach((line, i) => text(18, top + 42 + i * 22, line.slice(0, columns)))
      if (pane.running && pane.y < rows && pane.x < columns) rect(18 + pane.x * 10, top + 43 + pane.y * 22, 2, 19, teal)
    }
    rect(0, h - 34, w, 34, 0x184a50)
    label(16, h - 28, pane.kind === 'node' ? 'Ctrl G   Run / stop     Ctrl K   Watch / stop     Ctrl D   Output     Esc   Hide     Page Up / Down   History' : pane.items ? 'Arrows   Select      Enter   Open or run      Esc   Back' :
      (pane.kind === 'shell' ? 'F4' : 'F7') + '   Hide      Ctrl C   Interrupt      Shift Page Up / Down   History', 0xd6fff7)
  }
  if (popup) {
    const items = popup.items.slice(0, 6)
    const width = Math.min(w - x - 20, 540)
    const height = 16 + items.length * 25
    const px = Math.min(cx, w - width - 16)
    const py = cy + height + 25 > bottom ? cy - height - 4 : cy + 24
    rect(px, py, width, height, 0x415877)
    rect(px + 1, py + 1, width - 2, height - 2, 0x1b2940)
    items.forEach((item, i) => {
      if (popup.index === i) rect(px + 5, py + 7 + i * 25, width - 10, 25, 0x27506a)
      text(px + 12, py + 8 + i * 25, item.label.slice(0, Math.floor((width - 24) / 10)))
    })
  }
  if (doc.external && !ui.breakpoints && !ui.expression) {
    rect(0, h - 34, w, 34, 0x743a30)
    label(14, h - 28, doc.external, ink)
  }
  if (ui.breakpoints) {
    const { index, digits, file: only, confirm } = ui.breakpoints
    const items = (debug.parent || debug).entries(only)
    const rows = Math.min(Math.max(4, items.length), 12, Math.floor((h - 206) / 34))
    const start = Math.max(0, index - rows + 1)
    const px = 36
    const py = 80
    const width = w - 2 * px
    const height = 116 + rows * 34
    rect(px, py, width, height, 0x425b78)
    rect(px + 1, py + 1, width - 2, height - 2, panel)
    rect(px + 1, py + 1, width - 2, 44, 0x223652)
    label(px + 18, py + 12, 'BREAKPOINTS     ' + items.length + '    /    ' + (only ? doc.base : 'All files'), teal)
    label(px + width - 230, py + 12, 'Ctrl M    Close', dim)
    if (!items.length) label(px + 20, py + 62, 'No breakpoints in this view. F switches the file filter.', dim)
    items.slice(start, start + rows).forEach(({ file, line, point }, i) => {
      const y = py + 48 + 34 * i
      const log = point.kind === 'Logpoint'
      const color = point.disabled ? dim : log ? teal : point.kind === 'Condition' ? gold : red
      const path = file.startsWith('remote:/') ? file : relative(process.cwd(), file)
      if (i + start === index) rect(px + 2, y, width - 4, 33, 0x284665)
      rect(px + 16, y + 11, 10, 10, color)
      label(px + 36, y + 7, point.disabled ? 'Disabled' : point.kind, color)
      const size = Math.floor((width - 355) / 10)
      const location = (path + ':' + (line + 1)).slice(-size)
      text(px + 144, y + 5, location, ink)
      text(px + 164 + location.length * 10, y + 5, (point.expression || '').slice(0, Math.max(0, size - location.length - 2)), dim)
      label(px + width - 175, y + 7, 'Hits  ' + debug.count(point) + (point.from > 1 ? '    From  ' + point.from : ''), gold)
    })
    label(px + 18, py + height - 56, confirm ? 'Clear ' + items.length + ' listed breakpoints?     Enter   Confirm    Esc   Cancel' : digits === undefined
      ? 'Enter   Go to line    Space   Toggle    Del   Remove    I   Edit    H   First hit    R   Reset hits'
      : 'Break from hit   ' + digits + '|     Enter   Apply     Esc   Cancel', teal)
    label(px + 18, py + height - 31, 'F   Current file / all      D   Disable list      E   Enable list      T   Reset counts      C   Clear list', dim)
  }
  if (paused?.console) {
    const { input, cursor, scroll, menu, notice } = paused.console
    const { entries } = debug.console
    const top = Math.max(96, Math.floor(h * .43))
    const cols = Math.floor((w - 72) / 10)
    const end = entries.length - scroll
    const start = Math.max(0, end - Math.max(1, Math.floor((h - top - 158) / 52)))
    rect(0, top, w, h - top, 0x0a111d)
    rect(0, top, w, 39, 0x233149)
    label(16, top + 8, 'DEBUG CONSOLE', teal)
    label(190, top + 8, (debug.label || 'Main') + '    /    ' + paused.frame.name.slice(0, 25) + '    ' + doc.base + ':' + (paused.frame.pos.line + 1), ink)
    label(w - 221, top + 8, 'Expressions    ' + end + ' / ' + entries.length, dim)
    if (!entries.length) label(22, top + 62, 'Evaluate JavaScript in the selected frame. V8 checks expressions for side effects.', dim)
    entries.slice(start, end).forEach((entry, i) => {
      const y = top + 49 + 52 * i
      text(18, y, '> ' + entry.expression.slice(0, cols - 24), blue)
      text(w - 242, y, entry.file.slice(-22), dim)
      text(38, y + 22, entry.value.slice(0, cols), entry.failed ? red : teal)
    })
    rect(0, h - 106, w, 106, 0x18273e)
    if (menu) {
      const { names, index } = menu
      text(16, h - 100, 'Match ' + (index + 1) + '/' + names.length + '   ' + names[index].slice(0, 32), gold)
      text(510, h - 100, names.slice(index + 1).concat(names.slice(0, index)).slice(0, 5).join('   ').slice(0, Math.max(0, cols - 47)), dim)
    } else label(16, h - 100, notice || 'Tab   Complete     Up / Down   History     Ctrl U   Clear input     Ctrl L   Clear output', notice ? gold : dim)
    const offset = Math.max(0, cursor - cols + 2)
    rect(12, h - 69, w - 24, 34, 0x0a111d)
    text(22, h - 63, '> ' + (input.slice(offset, cursor) + '|' + input.slice(cursor)).slice(0, cols), ink)
    label(16, h - 28, 'Enter   Evaluate      Tab / Shift Tab   Cycle matches      PgUp / PgDn   Scroll      Esc   Close', teal)
  }
  if (paused?.details) {
    const { rows, lines, index, offset, full } = paused.details
    const items = lines || rows
    const count = Math.max(1, Math.floor((h - 200) / 25))
    const start = Math.max(0, index - count + 1)
    const width = Math.floor((w - 144) / 10)
    rect(32, 62, w - 64, h - 124, 0x466185)
    rect(33, 63, w - 66, h - 126, panel)
    rect(33, 63, w - 66, 43, 0x233149)
    label(54, 73, lines ? 'EXCEPTION DETAILS' : full ? 'RUNTIME STACK' : 'PROJECT STACK', lines ? red : gold)
    label(w - 242, 73, (debug.label || 'Main') + '    ' + (items.length ? index + 1 : 0) + ' / ' + items.length, dim)
    items.slice(start, start + count).forEach((item, i) => {
      const y = 110 + i * 25
      const n = i + start
      if (n === index) rect(34, y, w - 68, 25, 0x284665)
      if (lines) {
        text(54, y + 2, item.slice(offset, offset + width), n === 1 ? red : n === 0 || item === 'PROJECT FRAMES' || item === 'RUNTIME STACK' ? gold : ink)
      } else {
        const mapped = item.index !== undefined
        const path = item.file.startsWith(process.cwd() + '/') ? relative(process.cwd(), item.file) : item.file
        const location = path + ':' + (item.pos.line + 1) + ':' + (item.pos.character + 1)
        const size = Math.min(30, Math.floor(width / 3))
        text(48, y + 2, (mapped && item.index === paused.index ? '> ' : '  ') + String(n + 1), gold)
        text(106, y + 2, item.name.slice(0, size), mapped ? teal : dim)
        text(125 + size * 10, y + 2, location.slice(offset, offset + width - size - 2), mapped ? ink : dim)
      }
    })
    label(52, h - 93, !lines && items[index]?.index === undefined
      ? 'Runtime frame without project source     Tab   Project stack     Arrows   Navigate     Esc   Close'
      : lines ? 'Arrows   Scroll      PgUp / PgDn   Page      Home / End   Jump      Esc   Close'
      : 'Tab   Project / runtime     Enter   Open project frame     Arrows   Navigate     Esc   Close', teal)
  }
  if (ui.expression) {
    const { kind, doc, line, text: input } = ui.expression
    const color = kind === 'Condition' ? gold : teal
    const hint = kind === 'Variable' ? (ui.expression.expression ? 'Expression   Tab   Literal' : 'Literal   Tab   Expression') : kind === 'Evaluate' ? 'Tab   Watch' : kind === 'Watch' ? 'Up / Down   Browse     Del   Remove' : 'Tab   Condition / Logpoint'
    const title = kind === 'Variable' ? 'Set   ' + ui.expression.item.name + '    Current   ' + ui.expression.item.value.slice(0, 24) : kind === 'Watch' ? 'Watch   ' + (ui.expression.index === debug.settings.watches.length ? 'New' : ui.expression.index + 1)
      : kind + '   ' + (ui.expression.file?.split('/').at(-1) || doc.base).slice(-22) + ':' + (line + 1)
    rect(0, h - 82, w, 82, 0x18273e)
    rect(0, h - 82, w, 2, color)
    label(16, h - 72, title, color)
    label(Math.max(185, w - 555), h - 72, hint + '     Enter   Apply     Esc   Cancel', dim)
    rect(12, h - 41, w - 24, 32, panel)
    text(20, h - 37, '> ' + input.slice(-Math.floor((w - 80) / 10)) + '|')
  }
  if (pointer) {
    const { x, y } = pointer
    rect(x, y, 4, 16, 0x07111c)
    rect(x, y, 13, 4, 0x07111c)
    rect(x + 1, y + 1, 2, 14, ink)
    rect(x + 1, y + 1, 11, 2, ink)
  }
  return commands.join('\n') + '\nP\n'
}

export function hit (ui, x, y) {
  if (ui.width < 650 || ui.height < 400) return
  const { side, tabs, tabWidth, visible } = layout(ui)
  const doc = ui.active
  const { top, rows } = geometry(ui.width, ui.height)
  const bottom = ui.panel ? top : ui.height - 158
  if (ui.debug?.pause && y >= top) {
    const pause = ui.debug.pause
    const row = Math.floor((y - top - 42) / 22)
    if (row < 0 || row >= rows) return
    const frame = row + Math.max(0, pause.index - rows + 1)
    const variable = row + Math.max(0, pause.selected - rows + 1)
    if (x < ui.width * .41) return pause.frames[frame] && { frame }
    return pause.vars[variable] && { variable }
  }
  if (ui.panel && y >= top) {
    if (y < top + 36 && x >= ui.width - 50) return { panel: true, close: true }
    const row = Math.floor((y - top - 42) / 22)
    const index = Math.max(0, ui.panel.index - rows + 1) + row
    if (row >= 0 && row < rows && ui.panel.items?.[index]) return { panel: true, index }
    return { panel: true }
  }
  if (x < side) {
    const row = Math.floor((y - 90) / 26)
    const entry = ui.project.top + row
    if (row >= 0 && row < visible && ui.project.entries[entry]) return { entry }
  } else if (y >= 48 && y < 90) {
    const tab = tabs[Math.floor((x - side) / tabWidth)]
    if (tab) return { tab, close: (x - side) % tabWidth >= tabWidth - 36 }
  } else if (y >= 99 && y < bottom) {
    const line = doc.top + Math.floor((y - 99) / 23)
    if (x - side < 54 && line < doc.text.split('\n').length) return { breakpoint: line }
    if (ui.debug?.pause) return
    const character = doc.left + Math.max(0, Math.round((x - side - 74) / 10))
    doc.cursor = doc.offset({ line, character })
  } else {
    const issue = doc.issues[Math.floor((y - bottom - 38) / 26)]
    if (issue && y < bottom + 116) doc.cursor = doc.offset(issue.range.start)
  }
}
