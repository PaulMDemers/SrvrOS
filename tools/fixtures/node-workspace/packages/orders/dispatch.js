const { shipping } = require('pricing/shipping.js')
console.log('Sample shipping', shipping([{ kg: 1 }]))
const items = [{ kg: 2 }, { kg: 4 }]
const cost = shipping(items)
console.log('Dispatch cost', cost)

const http = require('node:http')
const server = http.createServer((request, response) => {
  if (request.url !== '/') {
    response.writeHead(404).end()
    return
  }
  response.setHeader('Content-Type', 'application/json')
  response.end(JSON.stringify({ cost }))
})
server.listen(3182, '0.0.0.0', () => console.log('Dispatch ready', cost))
