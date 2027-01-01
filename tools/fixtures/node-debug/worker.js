const { Worker, isMainThread, parentPort, workerData } = require('node:worker_threads')

function invoice(order) {
  const count = order.count
  const gross = count * order.rate
  const due = gross - order.credit
  return due
}

if (isMainThread) {
  const worker = new Worker(__filename, { workerData: { count: 7, rate: 12, credit: 4 } })
  worker.once('message', due => console.log('Invoice due', due))
} else {
  const due = invoice(workerData)
  parentPort.postMessage(due)
}
