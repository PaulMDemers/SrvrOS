// Give each Vite session its own heap, config loader, worker pool and cwd.
// The editor owns stdin. Closing it also stops the server on editor exit.
import { once } from 'node:events'
import { createServer } from 'vite'

const server = await createServer({
  root: process.cwd(),
  clearScreen: false,
  server: { host: process.argv[2], port: 5173, strictPort: true, open: false }
})
try {
  await server.listen()
  console.log('SRVR_CODE_LISTENING')
  process.stdin.resume()
  await once(process.stdin, 'end')
} finally {
  await server.close()
}
