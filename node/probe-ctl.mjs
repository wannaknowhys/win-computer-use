import fs from "node:fs"
import path from "node:path"
import { fileURLToPath } from "node:url"

const here = path.dirname(fileURLToPath(import.meta.url))
const outFile = path.join(here, "probe-out.txt")
const log = (s) => fs.appendFileSync(outFile, `${new Date().toISOString()} ${s}\n`)

try {
  log("step1 begin")
  const { rpc } = await import("./ctl.mjs")
  log("step2 ctl imported")
  const r = await rpc("ping", {})
  log(`step3 ${JSON.stringify(r)}`)
} catch (e) {
  log(`ERR ${e.stack}`)
}
log("done")