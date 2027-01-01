// Run from the guest terminal in the disposable Silver workflow.
const fs = require('node:fs')
const root = '/vol/shop/packages/'
const edit = process.argv[2]
if (edit === 'rates' || edit === 'zones') {
  const file = root + 'pricing/' + (edit === 'rates' ? 'src/price.ts' : 'shipping.js')
  const text = fs.readFileSync(file, 'utf8')
    .replace('\n\n', '\n\n  // revised schedule\n')
    .replace('quantity * rate', 'quantity * rate + 3')
    .replace('  const postage = 5 + weight * 4', '  // zone six\n  const postage = 5 + weight * 6')
  fs.writeFileSync(file, text)
} else if (edit === 'conflict') {
  fs.appendFileSync(root + 'orders/reject.js', '// updated externally\n')
} else {
  const ts = edit === 'price'
  const file = root + 'pricing/' + (ts ? 'src/price.ts' : 'shipping.js')
  const text = fs.readFileSync(file, 'utf8').replace('\n', '\n  // external update\n')
  if (ts) {
    fs.writeFileSync(file + '.tmp', text.replace('gross / 4', 'gross / 2'))
    fs.renameSync(file + '.tmp', file)
  } else {
    fs.writeFileSync(file, text.replace('weight * 3', 'weight * 4'))
  }
}
