const { shipping } = require('pricing/shipping.js')
const cost = shipping([{ kg: 1 }])
const budget = 3
if (cost > budget) throw new RangeError('Shipping exceeds budget')
