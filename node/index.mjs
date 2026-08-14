import http from "node:http"
import { spawn } from "node:child_process"
import { fileURLToPath } from "node:url"
import { rpc, reset } from "./ctl.mjs"
import { captureWithVision, askOnLastImage, llamaHealth, DEFAULT_PROMPT, locateElement } from "./vision.mjs"

const HOST = process.env.LISTEN_HOST || "127.0.0.2"
const PORT = Number(process.env.LISTEN_PORT || 31001)

function sendJson(res, code, obj) {
  const body = JSON.stringify(obj)
  res.writeHead(code, {
    "Content-Type": "application/json; charset=utf-8",
    "Content-Length": Buffer.byteLength(body),
  })
  res.end(body)
}

function readBody(req) {
  return new Promise((resolve, reject) => {
    const chunks = []
    req.on("data", (c) => chunks.push(c))
    req.on("end", () => {
      try {
        resolve(chunks.length ? JSON.parse(Buffer.concat(chunks).toString("utf8")) : {})
      } catch (e) {
        reject(new Error("bad json body"))
      }
    })
    req.on("error", reject)
  })
}

const server = http.createServer(async (req, res) => {
  try {
    if (req.method === "GET" && req.url === "/health") {
      let controller = "down"
      try {
        const h = await rpc("health", {})
        controller = h.ok && h.result ? "up" : "down"
      } catch {
        /* down */
      }
      return sendJson(res, 200, {
        controller,
        llama: await llamaHealth(),
        controllerSession: await (async () => {
          try {
            const h = await rpc("health", {})
            return h.ok ? h.result : null
          } catch {
            return null
          }
        })(),
      })
    }

    if (req.method === "POST" && req.url === "/screenshot") {
      const body = await readBody(req)
      try {
        const r = await captureWithVision({
          prompt: body?.prompt || DEFAULT_PROMPT,
          scope: body?.scope,
          region: body?.region,
        })
        return sendJson(res, 200, { ok: true, ...r, description: r.description })
      } catch (e) {
        return sendJson(res, 500, { ok: false, error: String(e?.message || e) })
      }
    }

    if (req.method === "POST" && req.url === "/locate") {
      const body = await readBody(req)
      try {
        const r = await locateElement({
          target: body?.target,
          region: body?.x != null
            ? { x: Number(body.x), y: Number(body.y), w: Number(body.w), h: Number(body.h) }
            : undefined,
          maxIterations: Number(body?.max_iterations) || undefined,
        })
        return sendJson(res, 200, { ok: true, ...r })
      } catch (e) {
        return sendJson(res, 500, { ok: false, error: String(e?.message || e) })
      }
    }

    if (req.method === "POST" && req.url === "/screenshot_prompt") {
      const body = await readBody(req)
      try {
        const text = await askOnLastImage(body?.prompt || DEFAULT_PROMPT)
        return sendJson(res, 200, { ok: true, description: text })
      } catch (e) {
        return sendJson(res, 500, { ok: false, error: String(e?.message || e) })
      }
    }

    if (req.method === "POST" && req.url === "/rpc") {
      const body = await readBody(req)
      if (!body || typeof body.method !== "string") {
        return sendJson(res, 400, { ok: false, error: "method required" })
      }
      try {
        const r = await rpc(body.method, body.params || {})
        return sendJson(res, 200, r.ok ? { ok: true, result: r.result } : { ok: false, error: r.error })
      } catch (e) {
        return sendJson(res, 502, { ok: false, error: String(e?.message || e) })
      }
    }

    if (req.method === "POST" && req.url === "/restart_middleware") {
      // 用 cmd start 拉起新实例(脱离当前作业), 等 1.5s 让旧进程先退出释放端口
      const script = `ping -n 2 127.0.0.1 >nul & start "" /min "${process.execPath}" "${fileURLToPath(import.meta.url)}"`
      spawn("cmd", ["/c", script], {
        detached: true,
        stdio: "ignore",
        windowsHide: true,
      }).unref()
      setTimeout(() => process.exit(0), 300)
      return sendJson(res, 200, { ok: true })
    }

    if (req.method === "POST" && req.url === "/restart_controller") {
      try {
        const r = await rpc("restart", {})
        reset()
        let up = false
        for (let i = 0; i < 50 && !up; i++) {
          await new Promise((s) => setTimeout(s, 200))
          try {
            const h = await rpc("health", {})
            up = !!(h.ok && h.result)
          } catch { /* down */ }
        }
        return sendJson(res, up ? 200 : 502, {
          ok: up,
          ...(up ? { restarted: true } : { error: "controller did not come back up in time" }),
        })
      } catch (e) {
        return sendJson(res, 500, { ok: false, error: String(e?.message || e) })
      }
    }

    if (req.method === "POST" && req.url === "/restart_llama") {
      try {
        spawn("taskkill", ["/F", "/IM", "llama-server.exe"], { windowsHide: true })
        await new Promise((s) => setTimeout(s, 1500))
        spawn("cmd", ["/c", "start", "", "cmd", "/k", "start-llama.bat"], {
          cwd: "F:\\Dev\\computer-use",
          detached: true,
          stdio: "ignore",
          windowsHide: false,
        }).unref()
        let up = false
        for (let i = 0; i < 50 && !up; i++) {
          await new Promise((s) => setTimeout(s, 300))
          try {
            const h = await llamaHealth()
            up = h === "up"
          } catch { /* down */ }
        }
        return sendJson(res, up ? 200 : 502, {
          ok: up,
          ...(up ? { restarted: true } : { error: "llama did not come back in time" }),
        })
      } catch (e) {
        return sendJson(res, 500, { ok: false, error: String(e?.message || e) })
      }
    }

    sendJson(res, 404, { ok: false, error: "not found" })
  } catch (e) {
    sendJson(res, 500, { ok: false, error: String(e?.message || e) })
  }
})

server.on("clientError", (_e, socket) => socket.end("HTTP/1.1 400 Bad Request\r\n\r\n"))

server.listen(PORT, HOST, () => {
  console.log(`middleware listening on ${HOST}:${PORT}`)
})