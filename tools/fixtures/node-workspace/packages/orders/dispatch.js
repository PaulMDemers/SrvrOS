const { shipping } = require('pricing/shipping.js')

const items = [{ kg: 2 }, { kg: 4 }]
const cost = shipping(items)
console.log('Dispatch cost', cost)
