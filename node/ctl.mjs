import net from "node:net"

// Persistent TCP JSON-RPC client with the length-prefixed frame protocol
// (u32 LE length + UTF-8 JSON payload). One shared socket, serialized writes.

let sock = null
let rx = Buffer.alloc(0)
let nextId = 1
const pending = new Map()
let connP = null

function frameBytes(id, method, params) {
  const body = Buffer.from(
    JSON.stringify({ jsonrpc: "2.0", id, method, params }),
    "utf8",
  )
  const head = Buffer.alloc(4)
  head.writeUInt32LE(body.length, 0)
  return Buffer.concat([head, body])
}

function onData(d) {
  rx = Buffer.concat([rx, d])
  while (rx.length >= 4) {
    const len = rx.readUInt32LE(0)
    if (rx.length < 4 + len) break
    const payload = rx.subarray(4, 4 + len)
    rx = rx.subarray(4 + len)
    let msg
    try {
      msg = JSON.parse(payload.toString("utf8"))
    } catch {
      continue
    }
    const p = pending.get(msg.id)
    if (p) {
      pending.delete(msg.id)
      p.resolve(msg.error ? { ok: false, error: msg.error } : { ok: true, result: msg.result })
    }
  }
}

function connectNow() {
  return new Promise((resolve, reject) => {
    const s = net.connect(Number(process.env.CU_PORT || 31002), process.env.CU_HOST || "127.0.0.2")
    s.setNoDelay(true)
    const fail = (e) => {
      if (sock === s) sock = null
      s.destroy()
      reject(e)
    }
    s.on("data", onData)
    s.once("connect", () => {
      sock = s
      resolve(s)
    })
    s.once("error", fail)
    s.once("close", () => {
      if (sock === s) sock = null
    })
  })
}

function ensure() {
  if (sock && !sock.destroyed) return Promise.resolve(sock)
  if (!connP) {
    connP = connectNow().finally(() => {
      connP = null
    })
  }
  return connP
}

export async function rpc(method, params) {
  const id = nextId++
  const s = await ensure()
  return new Promise((resolve) => {
    pending.set(id, { resolve })
    try {
      s.write(frameBytes(id, method, params || {}))
    } catch (e) {
      pending.delete(id)
      resolve({ ok: false, error: { message: String(e?.message || e) } })
    }
  })
}

// If the controller restarts, drop the rejected socket so the next call reconnects.
export function reset() {
  if (sock) {
    sock.destroy()
    sock = null
  }
}