import { price } from 'pricing'
console.log('Sample price', price(2, 25))
const units = 12
const total = price(units, 25)
console.log('Order total', total)

try {
  if (total > 230) throw new RangeError('Order exceeds credit limit')
} catch (error) {
  console.log('Review required', String(error))
}
