const { readFileSync } = require('node:fs')

interface Row {
  amount: number
}

function summarize(rows: Row[]) {
  const count = rows.length
  const total = rows.reduce((sum, row) => sum + row.amount, 0)
  const average = total / count
  return { count, total, average }
}

const rows: Row[] = JSON.parse(readFileSync(process.argv[2], 'utf8'))
process.stdin.once('data', () => {
  console.log(JSON.stringify(summarize(rows)))
  process.stdin.pause()
})
console.log('Report ready')
