// Half-open line edits in base coordinates. Split large ranges at unique
// common lines. Bound the LCS table and conservatively group opaque rewrites.
export function edits (a, b) {
  const result = []
  let budget = 4000000
  function range (i, end, j, limit, depth) {
    while (i < end && j < limit && a[i] === b[j]) { i++; j++ }
    while (i < end && j < limit && a[end - 1] === b[limit - 1]) { end--; limit-- }
    if (i === end && j === limit) return
    const width = limit - j + 1
    const size = width * (end - i + 1)
    if (i === end || j === limit || size > Math.min(budget, 500000)) {
      if (i < end && j < limit && depth < 12) {
        const unique = (lines, lo, hi) => {
          const rows = new Map()
          for (let k = lo; k < hi; k++) rows.set(lines[k], rows.has(lines[k]) ? -1 : k)
          return rows
        }
        const left = unique(a, i, end)
        const right = unique(b, j, limit)
        let x, y
        for (const [line, pos] of left) {
          const other = right.get(line)
          if (pos < 0 || !(other >= 0)) continue
          if (x === undefined || Math.abs(2 * pos - i - end) < Math.abs(2 * x - i - end)) {
            x = pos
            y = other
          }
        }
        if (x !== undefined) {
          range(i, x, j, y, depth + 1)
          range(x + 1, end, y + 1, limit, depth + 1)
          return
        }
      }
      result.push({ start: i, end, lines: b.slice(j, limit) })
      return
    }
    budget -= size
    const table = new Uint32Array(size)
    const at = (x, y) => (x - i) * width + y - j
    for (let x = end - 1; x >= i; x--) {
      for (let y = limit - 1; y >= j; y--) {
        table[at(x, y)] = a[x] === b[y] ? 1 + table[at(x + 1, y + 1)]
          : Math.max(table[at(x + 1, y)], table[at(x, y + 1)])
      }
    }
    let x = i
    let y = j
    while (x < end || y < limit) {
      if (x < end && y < limit && a[x] === b[y]) { x++; y++; continue }
      const start = x
      const from = y
      while ((x < end || y < limit) && (x === end || y === limit || a[x] !== b[y])) {
        if (y === limit || (x < end && table[at(x + 1, y)] >= table[at(x, y + 1)])) x++
        else y++
      }
      result.push({ start, end: x, lines: b.slice(from, y) })
    }
  }
  range(0, a.length, 0, b.length, 0)
  return result
}

function version (base, start, end, changes, side) {
  let cursor = start
  const lines = []
  for (const change of changes) {
    if (change.side !== side) continue
    for (; cursor < change.start; cursor++) lines.push(base[cursor])
    for (const line of change.lines) lines.push(line)
    cursor = change.end
  }
  return lines.concat(base.slice(cursor, end))
}

export function compare (original, local, disk) {
  const base = original.split('\n')
  const changes = [local, disk].flatMap((text, side) =>
    edits(base, text.split('\n')).map(edit => ({ ...edit, side })))
  changes.sort((a, b) => a.start - b.start || a.end - b.end)
  const chunks = []
  const conflicts = []
  let cursor = 0
  let row = 0
  let left = 1
  let right = 1
  function add (ours, theirs, prior, kind) {
    const height = Math.max(ours.length, theirs.length, prior.length)
    if (!height) return
    const chunk = { start: cursor + 1, ours, theirs, prior, kind, row, height, left, right }
    if (kind === 'conflict') conflicts.push(chunk)
    chunks.push(chunk)
    row += height
    left += ours.length
    right += theirs.length
  }
  function context (end) {
    const lines = base.slice(cursor, end)
    add(lines, lines, lines, 'same')
  }
  for (let i = 0; i < changes.length;) {
    const start = changes[i].start
    context(start)
    cursor = start
    const first = i
    let end = changes[i++].end
    // Insertions at a replacement boundary are independent. Two
    // insertions at the same boundary need an explicit ordering.
    while (i < changes.length && (changes[i].start < end ||
      (start === end && changes[i].start === start && changes[i].end === end))) {
      end = Math.max(end, changes[i++].end)
    }
    const group = changes.slice(first, i)
    const ours = version(base, start, end, group, 0)
    const theirs = version(base, start, end, group, 1)
    const same = ours.length === theirs.length && ours.every((line, n) => line === theirs[n])
    const kind = same ? 'both' : group.length > 1 ? 'conflict' : group[0].side ? 'disk' : 'local'
    add(ours, theirs, base.slice(start, end), kind)
    cursor = end
  }
  context(base.length)
  return { chunks, conflicts, rows: row, disk, index: 0, top: 0, offset: 0 }
}

export function mergedText (review) {
  if (review.conflicts.some(item => !item.choice)) throw new Error('Resolve every conflict first')
  return review.chunks.flatMap(item => {
    if (item.choice === 'both') return item.ours.concat(item.theirs)
    if (item.choice === 'base') return item.prior
    return item.kind === 'disk' || item.choice === 'disk' ? item.theirs : item.ours
  }).join('\n')
}
