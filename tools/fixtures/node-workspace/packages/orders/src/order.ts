import { price } from 'pricing'

const units = 12
const total = price(units, 25)
console.log('Order total', total)
