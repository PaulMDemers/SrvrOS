import { spawn } from 'node:child_process'
import { once } from 'node:events'
import { pathToFileURL } from 'node:url'
import { messages, frame } from './rpc.mjs'

// Keep reading even while the user is idle. Replies can arrive out of order
// and either server can ask the client to refresh diagnostics.
export async function language (program, folders, refresh) {
  const types = program === 'tsc'
  const child = spawn('./node_modules/.bin/' + program, types ? ['--lsp', '--stdio'] : ['--lsp'],
    { stdio: ['pipe', 'pipe', 'inherit'] })
  const closed = once(child, 'close')
  const pending = new Map()
  let next = 0
  let failure
  function fail (error) {
    failure = error
    for (const { reject } of pending.values()) reject(error)
    pending.clear()
  }
  child.stdin.on('error', fail)
  function send (message) {
    if (failure) throw failure
    child.stdin.write(frame(message))
  }
  function request (method, params) {
    return new Promise((resolve, reject) => {
      const id = ++next
      send({ method, params, id })
      pending.set(id, { resolve, reject })
    })
  }
  async function receive () {
    for await (const msg of messages(child.stdout)) {
      if (msg.method) {
        if (msg.id === undefined) continue
        if (msg.method === 'workspace/diagnostic/refresh') {
          send({ id: msg.id, result: null })
          refresh()
        } else {
          send({ id: msg.id, error: { code: -32601, message: 'Unsupported ' + msg.method } })
        }
      } else {
        const task = pending.get(msg.id)
        if (!task) continue
        pending.delete(msg.id)
        if (msg.error) task.reject(new Error(program + ' ' + msg.error.message))
        else task.resolve(msg.result)
      }
    }
    fail(new Error(program + ' closed'))
  }
  const reader = receive().catch(fail)
  closed.catch(fail)
  try {
    const info = await request('initialize', {
      processId: process.pid, rootUri: pathToFileURL(process.cwd()).href,
      workspaceFolders: folders,
      capabilities: {
        workspace: { diagnostics: { refreshSupport: true } },
        textDocument: { diagnostic: {}, hover: {}, completion: {}, definition: {} }
      }
    })
    if (!info.capabilities.diagnosticProvider) throw new Error(program + ' needs pull diagnostics')
    send({ method: 'initialized', params: {} })
    return {
      request,
      notify: (method, params) => send({ method: 'textDocument/' + method, params }),
      async close () {
        try {
          await request('shutdown', types ? undefined : null)
          send({ method: 'exit', params: types ? undefined : null })
        } finally {
          child.stdin.end()
        }
        await reader
        const [code] = await closed
        if (code !== 0) throw new Error(program + ' shutdown failed')
      }
    }
  } catch (error) {
    child.kill()
    throw error
  }
}
