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

export function view ({ width: w, height: h, docs, active: doc, status, popup, online, search, pointer, dev }) {
  const side = w >= 1060 ? 218 : 0
  const x = side + 74
  const bottom = h - 158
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
  const lines = doc.text.split('\n')
  const { line: row, character: col } = doc.position()
  const top = doc.top = Math.max(0, Math.min(row, Math.max(doc.top, row - rows + 1)))
  const left = doc.left = Math.max(0, Math.min(col, Math.max(doc.left, col - cols + 1)))
  rect(0, 0, w, h, 0x0e1625)
  rect(0, 0, w, 48, 0x1c2940)
  rect(18, 10, 30, 28, teal)
  text(23, 13, '<>', 0x0d2330)
  text(60, 10, 'Srvr Code', ink, 2)
  label(238, 13, search === null ? doc.name : 'Find   ' + search + '|', search === null ? dim : teal)
  for (const [i, name] of ['TypeScript', 'Oxlint'].entries()) {
    const sx = w - 230 + 131 * i
    rect(sx, 21, 7, 7, online ? teal : gold)
    label(sx + 16, 13, name)
  }
  if (side) {
    rect(0, 48, side, h - 48, panel)
    rect(side - 1, 48, 1, h - 48, line)
    label(20, 68, 'OPEN FILES', dim)
    docs.forEach((d, i) => {
      const y = 106 + i * 63
      if (y + 62 > bottom - 84) return
      if (d === doc) {
        rect(0, y, side - 1, 58, 0x21334b)
        rect(0, y, 3, 58, teal)
      }
      label(20, y + 5, (d.dirty ? '* ' : '') + d.base.slice(0, 19), d === doc ? teal : ink)
      label(20, y + 29, d.folder.slice(0, 20), dim)
    })
    for (const [i, hint] of [dev ? 'F5   Stop Vite' : 'F5   Start Vite', 'F6   Next file', 'F8   Next problem', 'Ctrl F   Find', 'Ctrl Q   Quit'].entries()) {
      label(20, h - 199 + 30 * i, hint, dim)
    }
  }
  rect(side, 48, w - side, 42, panel)
  rect(side, 88, w - side, 2, line)
  text(side + 20, 59, doc.react ? 'TSX' : 'TS', doc.react ? teal : blue)
  label(side + 68, 59, doc.base + (doc.dirty ? '   *' : ''))
  label(w - 412, 59, dev || 'F5   Start Vite', dev ? teal : dim)
  label(w - 185, 59, doc.dirty ? 'Unsaved changes' : 'Saved', doc.dirty ? gold : dim)
  for (let i = top; i < top + rows && i < lines.length; ++i) {
    const y = 99 + (i - top) * 23
    if (row === i) rect(side, y, w - side, 23, 0x1a2a41)
    text(side + 12, y, String(i + 1).padStart(4), i === row ? teal : 0x7488a6)
    const source = lines[i].slice(left, left + cols).replace(/\t/g, ' ')
    let start = 0
    for (const { index, 0: word } of source.matchAll(tokens)) {
      text(x + start * 10, y, source.slice(start, index))
      const color = word.startsWith('//') ? dim : /^['"]/.test(word) ? teal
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
  rect(cx, cy + 1, 2, 20, teal)
  rect(w - 8, 98 + Math.floor((bottom - 142) * top / lines.length), 4, 32, dim)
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
  if (!doc.issues.length) label(side + 20, bottom + 44, doc.checked ? 'No issues found' : 'Checking document...', dim)
  rect(0, h - 34, w, 34, 0x184a50)
  label(16, h - 28, 'Ctrl S   Save      Ctrl Z   Undo      Ctrl Space   Complete      F1   Hover      F2   Fix', 0xd6fff7)
  text(w - 160, h - 28, 'Ln ' + (row + 1) + '  Col ' + (col + 1), 0xd6fff7)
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
  const side = ui.width >= 1060 ? 218 : 0
  const doc = ui.active
  const bottom = ui.height - 158
  if (x < side) {
    const index = Math.floor((y - 106) / 63)
    if (ui.docs[index] && 106 + index * 63 + 62 <= bottom - 84) ui.active = ui.docs[index]
  } else if (y >= 99 && y < bottom) {
    const line = doc.top + Math.floor((y - 99) / 23)
    const character = doc.left + Math.max(0, Math.round((x - side - 74) / 10))
    doc.cursor = doc.offset({ line, character })
  } else {
    const issue = doc.issues[Math.floor((y - bottom - 38) / 26)]
    if (issue && y < bottom + 116) doc.cursor = doc.offset(issue.range.start)
  }
}
