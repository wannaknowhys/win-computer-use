import { tool } from "@opencode-ai/plugin"

const MIDDLEWARE =
  process.env.COMPUTER_USE_MIDDLEWARE || "http://127.0.0.2:31001"

async function post(path: string, body?: unknown): Promise<any> {
  let resp: Response
  try {
    resp = await fetch(`${MIDDLEWARE}${path}`, {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify(body ?? {}),
    })
  } catch (e) {
    throw new Error(`middleware unreachable: ${(e as Error).message}`)
  }
  let json: any
  try {
    json = await resp.json()
  } catch {
    throw new Error(`middleware ${resp.status} (non-json reply)`)
  }
  if (!resp.ok || json.ok === false) {
    throw new Error((json && json.error) || `middleware ${resp.status}`)
  }
  return json
}

async function cu(method: string, params: Record<string, unknown> = {}): Promise<any> {
  const json = await post("/rpc", { method, params })
  return json.result
}

function fmt(name: string, obj: Record<string, unknown>): string {
  const lines = [`## ${name}`]
  for (const [k, v] of Object.entries(obj ?? {})) {
    if (v === undefined) continue
    if (v !== null && typeof v === "object") lines.push(`- **${k}**: ${JSON.stringify(v)}`)
    else lines.push(`- **${k}**: ${v}`)
  }
  return lines.join("\n")
}

function parseRegion(s?: string): { x: number; y: number; w: number; h: number } | undefined {
  if (!s) return undefined
  const [x, y, w, h] = s.split(",").map(Number)
  if (![x, y, w, h].every(Number.isFinite)) return undefined
  return { x, y, w, h }
}

const s = tool.schema
const optStr = (desc: string) => s.string().optional().describe(desc)
const optNum = (desc: string) => s.number().optional().describe(desc)
const optEnum = (values: readonly string[], desc: string) => s.enum(values).optional().describe(desc)

export const ComputerUsePlugin = async () => {
  return {
    tool: {
      wannaknow_computer_use_health: tool({
        description:
          "Check controller (pure-C) + vision model (llama-server) status and the controller session diagnostics. Call this first.",
        args: {},
        async execute() {
          try {
            const resp = await fetch(`${MIDDLEWARE}/health`)
            const j = await resp.json()
            return fmt("health", j)
          } catch (e) {
            return fmt("health", { error: (e as Error).message })
          }
        },
      }),

      "wannaknow_computer_use_rpc": tool({
        description:
          "Execute one raw controller RPC method directly. Methods: screen_info, mouse_pos, capture, mode_set, mouse_move, mouse_move_delta, mouse_click, mouse_down, mouse_up, mouse_drag, mouse_wheel, mouse_recenter, key_press, key_down, key_up, key_combo, key_type, clipboard_get, clipboard_set, window_list, window_focus, foreground.",
        args: {
          method: s.string().describe("RPC method name"),
          params: optStr("params as JSON object string"),
        },
        async execute(args) {
          let params = {}
          if (args.params) {
            try {
              params = JSON.parse(args.params)
            } catch {
              return "### cu.rpc\n- error: params must be a valid JSON object string"
            }
          }
          return `### ${args.method}\n\`\`\`json\n${JSON.stringify(
            await cu(args.method, params),
            null,
            2,
          )}\n\`\`\``
        },
      }),

      wannaknow_computer_use_screen_info: tool({
        description:
          "Physical and virtual screen layout: width/height of primary, virtual desktop rect, DPI, monitor count. Coordinates map 1:1 to屏幕截图 pixels.",
        args: {},
        async execute() {
          return fmt("screen_info", await cu("screen_info"))
        },
      }),

      wannaknow_computer_use_mouse_pos: tool({
        description: "Current absolute cursor position in physical pixels.",
        args: {},
        async execute() {
          return fmt("mouse_pos", await cu("mouse_pos"))
        },
      }),

      wannaknow_computer_use_mouse_move: tool({
        description:
          "Move the cursor to absolute (x, y) in physical pixels, top-left origin, same system as the screenshot.",
        args: { x: s.number().describe("x"), y: s.number().describe("y") },
        async execute(args) {
          return fmt("mouse_move", await cu("mouse_move", { x: args.x, y: args.y }))
        },
      }),

      wannaknow_computer_use_mouse_move_delta: tool({
        description:
          "Move the cursor by relative delta (dx, dy). For fullscreen camera rotation games that recenter the cursor themselves.",
        args: {
          dx: s.number().describe("pixel delta (+ right)"),
          dy: s.number().describe("pixel delta (+ down)"),
        },
        async execute(args) {
          return fmt("mouse_move_delta", await cu("mouse_move_delta", { dx: args.dx, dy: args.dy }))
        },
      }),

      wannaknow_computer_use_mouse_click: tool({
        description:
          "Click a button at the current cursor, or after moving to (x,y). count 1-2.",
        args: {
          button: optEnum(["left", "right", "middle"], "default left"),
          x: optNum("optional coordinate"),
          y: optNum("optional coordinate"),
          count: optNum("click count, default 1"),
        },
        async execute(args) {
          return fmt(
            "mouse_click",
            await cu("mouse_click", {
              button: args.button,
              x: args.x,
              y: args.y,
              count: args.count,
            }),
          )
        },
      }),

      wannaknow_computer_use_mouse_down: tool({
        description: "Hold a mouse button down (for drags / game actions).",
        args: { button: optEnum(["left", "right", "middle"], "default left") },
        async execute(args) {
          return fmt("mouse_down", await cu("mouse_down", { button: args.button }))
        },
      }),

      wannaknow_computer_use_mouse_up: tool({
        description: "Release a held mouse button.",
        args: { button: optEnum(["left", "right", "middle"], "default left") },
        async execute(args) {
          return fmt("mouse_up", await cu("mouse_up", { button: args.button }))
        },
      }),

      wannaknow_computer_use_mouse_drag: tool({
        description: "Drag with the given button from (x1,y1) to (x2,y2) over several steps.",
        args: {
          x1: s.number().describe("start x"),
          y1: s.number().describe("start y"),
          x2: s.number().describe("end x"),
          y2: s.number().describe("end y"),
          button: optEnum(["left", "right", "middle"], "default left"),
          steps: optNum("interpolation steps, default 20"),
        },
        async execute(args) {
          return fmt("mouse_drag", await cu("mouse_drag", args))
        },
      }),

      wannaknow_computer_use_mouse_wheel: tool({
        description: "Scroll wheel by delta (positive scrolls away/forward). Optionally hover (x,y) first.",
        args: { delta: s.number().describe("wheel delta"), x: optNum("optional"), y: optNum("optional") },
        async execute(args) {
          return fmt("mouse_wheel", await cu("mouse_wheel", { delta: args.delta, x: args.x, y: args.y }))
        },
      }),

      wannaknow_computer_use_mouse_recenter: tool({
        description:
          "Jump the cursor to absolute (x,y). With mode_set relative this completes the 'rotate then recenter' cycle used by camera games.",
        args: { x: s.number().describe("recenter x"), y: s.number().describe("recenter y") },
        async execute(args) {
          return fmt("mouse_recenter", await cu("mouse_recenter", { x: args.x, y: args.y }))
        },
      }),

      wannaknow_computer_use_mode_set: tool({
        description:
          "Switch cursor input mode between absolute (normal desktop UI) and relative (fullscreen camera rotation).",
        args: { mode: s.enum(["absolute", "relative"]) },
        async execute(args) {
          return fmt("mode_set", await cu("mode_set", { mode: args.mode }))
        },
      }),

      wannaknow_computer_use_key_press: tool({
        description:
          "Press+release a key. Names: letters/digits, enter, esc, tab, space, ctrl, shift, alt, win, f1..f24, up/down/left/right, home, end, pageup, pagedown, del, ins...",
        args: { key: s.string().describe("key name") },
        async execute(args) {
          return fmt("key_press", await cu("key_press", { key: args.key }))
        },
      }),

      wannaknow_computer_use_key_down: tool({
        description: "Hold a key down by name.",
        args: { key: s.string().describe("key name") },
        async execute(args) {
          return fmt("key_down", await cu("key_down", { key: args.key }))
        },
      }),

      wannaknow_computer_use_key_up: tool({
        description: "Release a held key by name.",
        args: { key: s.string().describe("key name") },
        async execute(args) {
          return fmt("key_up", await cu("key_up", { key: args.key }))
        },
      }),

      wannaknow_computer_use_key_combo: tool({
        description:
          "Chord keys, e.g. ctrl+shift+a. Pass keys as a comma string ('ctrl,shift,a') or a JSON-array string.",
        args: { keys: s.string().optional().describe("ctrl,shift,a or [\"ctrl\",\"a\"]") },
        async execute(args) {
          const str = args.keys || ""
          const data = str.trim().startsWith("[")
            ? JSON.parse(str)
            : str.split(",").map((x) => x.trim()).filter(Boolean)
          if (!Array.isArray(data) || data.length === 0) {
            return "### key_combo\n- error: empty key list"
          }
          return fmt("key_combo", await cu("key_combo", { keys: data }))
        },
      }),

      wannaknow_computer_use_key_type: tool({
        description: "Type arbitrary text (letters, digits, punctuation, newlines).",
        args: { text: s.string().describe("text to type") },
        async execute(args) {
          return fmt("key_type", await cu("key_type", { text: args.text }))
        },
      }),

      wannaknow_computer_use_clipboard_get: tool({
        description: "Read clipboard text.",
        args: {},
        async execute() {
          return fmt("clipboard_get", await cu("clipboard_get"))
        },
      }),

      wannaknow_computer_use_clipboard_set: tool({
        description: "Write text into the clipboard.",
        args: { text: s.string().describe("text to store") },
        async execute(args) {
          return fmt("clipboard_set", await cu("clipboard_set", { text: args.text }))
        },
      }),

      wannaknow_computer_use_window_list: tool({
        description: "List top-level visible windows with titles and handles.",
        args: {},
        async execute() {
          return fmt("window_list", await cu("window_list"))
        },
      }),

      wannaknow_computer_use_window_focus: tool({
        description: "Bring the window whose title contains `title` to the foreground.",
        args: { title: s.string().describe("title substring") },
        async execute(args) {
          return fmt("window_focus", await cu("window_focus", { title: args.title }))
        },
      }),

      wannaknow_computer_use_foreground: tool({
        description: "Return the currently focused window's title and handle.",
        args: {},
        async execute() {
          return fmt("foreground", await cu("foreground"))
        },
      }),

      wannaknow_computer_use_locate: tool({
        description:
          "Iteratively zoom into the screen to find the exact absolute pixel coordinate of a target UI element/object. Returns the center (x, y). Use this before mouse_move/click when a button's position is uncertain.",
        args: {
          target: s.string().describe("describe the element to locate, e.g. 'the 进入 button in 隧洞遗器推荐 row'"),
          x: optNum("optional initial region left"),
          y: optNum("optional initial region top"),
          w: optNum("optional initial region width"),
          h: optNum("optional initial region height"),
        },
        async execute(args) {
          const region = args.x != null
            ? { x: args.x, y: args.y, w: args.w, h: args.h }
            : undefined
          const json = await post("/locate", {
            target: args.target,
            ...(region ? { ...region } : {}),
          })
          const lines = [`## locate`, `- **name**: ${args.target}`]
          for (const k of ["x", "y", "iterations", "confirmed"]) {
            if (json[k] !== undefined) lines.push(`- **${k}**: ${json[k]}`)
          }
          if (json.region) lines.push(`- **region**: ${JSON.stringify(json.region)}`)
          return lines.join("\n")
        },
      }),

      screenshot_description: tool({
        description:
          "Capture the screen, run it through the local Qwen3-VL, and return a text description — meant for single-text models. Give `prompt` to focus the description.",
        args: {
          prompt: optStr("question such as 'Describe the layout', optional"),
          scope: optEnum(["screen", "region"], "default screen"),
          region: optStr("for scope=region: x,y,w,h"),
        },
        async execute(args) {
          const json = await post("/screenshot", {
            scope: args.scope || "screen",
            region: parseRegion(args.region),
          })
          return fmt("screenshot_description", {
            width: json.width,
            height: json.height,
            description: json.description,
          })
        },
      }),

      wannaknow_computer_use_screenshot_prompt: tool({
        description:
          "Ask a follow-up question about the last screenshot without recapturing (the image is cached by the middleware).",
        args: { prompt: s.string().describe("follow-up question") },
        async execute(args) {
          const json = await post("/screenshot_prompt", { prompt: args.prompt })
          return fmt("screenshot_prompt", { description: json.description })
        },
      }),
    },
  }
}