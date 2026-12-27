// Normally a child process. Compact sessions use a worker with an explicit project root.
// The editor owns stdin. Closing it also stops the server on editor exit.
import { once } from 'node:events'
import { parentPort, workerData } from 'node:worker_threads'
import { createServer } from 'vite'

const server = await createServer({
  root: workerData?.root ?? process.cwd(),
  clearScreen: false,
  server: { host: workerData?.host ?? process.argv[2], port: 5173, strictPort: true, open: false }
})
try {
  await server.listen()
  console.log('SRVR_CODE_LISTENING')
  if (parentPort) {
    await once(parentPort, 'message')
    parentPort.close()
  } else {
    process.stdin.resume()
    await once(process.stdin, 'end')
  }
} finally {
  await server.close()
}
