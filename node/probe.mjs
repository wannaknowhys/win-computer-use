import fs from "node:fs"
import path from "node:path"
import { fileURLToPath } from "node:url"

const __dirname = path.dirname(fileURLToPath(import.meta.url))
const outFile = path.join(__dirname, "..", "probe-out.txt")
const log = (s) => fs.appendFileSync(outFile, `${new Date().toISOString()} ${s}\n`)

log("start")

const { rpc } = await import("./ctl.mjs")
const { llamaHealth, askRealImage } = await import("./vision.mjs")
const { bgraToPng } = await import("./png.mjs")

try {
  const ping = await rpc("ping", {})
  log(`ctl ping: ${JSON.stringify(ping)}`)
} catch (e) {
  log(`ctl ping ERR: ${e.message}`)
}

try {
  const h = await llamaHealth()
  log(`llama health: ${h}`)
} catch (e) {
  log(`llama health ERR: ${e.message}`)
}

try {
  const cap = await rpc("capture", { scope: "region", region: { x: 300, y: 300, w: 640, h: 400 } })
  if (!cap.ok) {
    log(`capture: ${JSON.stringify(cap)}`)
  } else {
    const bgra = Buffer.from(cap.result.data, "base64")
    const png = bgraToPng(cap.result.width, cap.result.height, bgra)
    log(`capture ok ${cap.result.width}x${cap.result.height}, png ${png.length} bytes`)
    const sys =
      "Reply ONLY as one line with three space-separated numbers: px py zoom. " +
      "px,py = coordinate (0..1) of the CENTER of the target in the image. " +
      "zoom=1 means target already centered. If centered reply: 0.5 0.5 1"
    log("asking VL (this may take up to 2min)...")
    const t = await askRealImage(png, `Target: the 进入 button in the 隧洞遗器推荐 row. ${sys}`)
    log(`VL reply: ${JSON.stringify(t)}`)
  }
} catch (e) {
  log(`vision chain ERR: ${e.message}`)
}
log("done")