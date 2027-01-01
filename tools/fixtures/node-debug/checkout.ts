import { createServer } from 'node:http'

interface Cart {
  units: number
  price: number
}

function checkout(cart: Cart): number {
  const units = cart.units
  const amount = units * cart.price
  const discount = units >= 5 ? amount / 4 : 0
  return amount - discount
}

const server = createServer((req, res) => {
  const units = Number(new URL(req.url!, 'http://localhost').searchParams.get('qty'))
  const total = checkout({ units, price: 80 })
  res.end(JSON.stringify({ total }))
  server.close()
})
server.listen(3181, '0.0.0.0', () => console.log('Checkout ready'))
