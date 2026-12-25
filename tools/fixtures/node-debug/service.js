const http = require('node:http')

function quote(order) {
  const qty = order.quantity
  const subtotal = qty * order.price
  const total = subtotal + Math.round(subtotal / 10)
  return total
}

const server = http.createServer((req, res) => {
  const quantity = Number(new URL(req.url, 'http://localhost').searchParams.get('qty'))
  const total = quote({ quantity, price: 75 })
  res.end(JSON.stringify({ total }))
  server.close()
})
server.listen(3180, '0.0.0.0', () => console.log('Quotes ready'))
