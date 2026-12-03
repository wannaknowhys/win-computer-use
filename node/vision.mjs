import { rpc } from "./ctl.mjs"
import { bgraToPng } from "./png.mjs"

const LLAMA_HOST = process.env.LLAMA_HOST || "127.0.0.1"
const LLAMA_PORT = Number(process.env.LLAMA_PORT || 31000)
const LLAMA_URL = `http://${LLAMA_HOST}:${LLAMA_PORT}/v1/chat/completions`

const MODEL = process.env.VL_MODEL || "qwen3-vl"

export const DEFAULT_PROMPT =
  "You are a computer vision agent inspecting a desktop screenshot. " +
  "Describe precisely: overall layout; every window, button and control you can see " +
  "with its approximate pixel position (x, y in pixels, origin at top-left); " +
  "and the current mouse cursor location. Use concise bullet points."

let lastImage = null // Buffer (PNG) of the most recent screenshot

export async function captureWithVision({ prompt, scope, region }) {
  const cap = await rpc("capture", { scope: scope || "screen", region })
  if (!cap.ok) throw new Error(cap.error?.message || "capture failed")
  const { x, y, width, height, data } = cap.result
  const bgra = Buffer.from(data, "base64")
  const png = bgraToPng(width, height, bgra)
  lastImage = png
  const text = await ask(prompt)
  return { width, height, x, y, description: text }
}

export async function askOnLastImage(prompt) {
  if (!lastImage) throw new Error("no screenshot stored yet")
  return await ask(prompt)
}

async function ask(userPrompt) {
  if (!lastImage) throw new Error("no screenshot stored yet")
  const b64 = lastImage.toString("base64")
  const body = {
    model: MODEL,
    temperature: 0.2,
    max_tokens: 1024,
    stream: false,
    messages: [
      {
        role: "user",
        content: [
          { type: "text", text: userPrompt.trim() || DEFAULT_PROMPT },
          {
            type: "image_url",
            image_url: { url: `data:image/png;base64,${b64}`, detail: "auto" },
          },
        ],
      },
    ],
  }
  const resp = await fetch(LLAMA_URL, {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(body),
  })
  if (!resp.ok) throw new Error(`llama ${resp.status}: ${await resp.text()}`)
  const json = await resp.json()
  return json?.choices?.[0]?.message?.content?.trim() ?? ""
}

export async function llamaHealth() {
  try {
    const resp = await fetch(`http://${LLAMA_HOST}:${LLAMA_PORT}/health`)
    return resp.ok ? "up" : "down"
  } catch {
    return "down"
  }
}

/* ------------------------------------------------------------------ */
/*  Iterative visual locating (coarse → converge on a target point)    */
/* ------------------------------------------------------------------ */

const LOCATE_MAX_ITER = 12
const LOCATE_CONFIRM = 1
const LOCATE_ZOOM_IN = 0.5 // zoom<1: 缩到一半
const LOCATE_ZOOM_OUT = 1.5 // zoom>1: 放到 1.5 倍
const LOCATE_MIN_W = 220 // 收敛前 region 宽必须缩到至少这么小
const LOCATE_FLOOR_W = 96 // region 宽低于此不再缩小: 防缩到几像素让 VL 幻觉

function buildLocatePrompt(target) {
  return (
    `Target: the TEXT "${target}" — the exact characters printed on the button (e.g. 进入). Do NOT treat icons, card art, titles, or background elements as the target: only the characters themselves.\n` +
    `Reply ONLY as one line with three space-separated numbers: px py zoom\n` +
    `px,py = relative position of the CENTER of the target TEXT within this image (0..1, top-left origin).\n` +
    `zoom  = MUST be exactly 1.5 or 0.5. Pick 0.5 to zoom IN (get closer to the target text, smaller view). Pick 1.5 to zoom OUT (see more context, larger view).\n` +
    `Only if the target text is clearly readable AND near the image center, reply: 0.5 0.5 0.5`
  )
}

function clamp(v, lo, hi) {
  return v < lo ? lo : v > hi ? hi : v;
}

export async function askRealImage(png, userPrompt) {
  const b64 = png.toString("base64");
  const body = {
    model: MODEL,
    temperature: 0.2,
    max_tokens: 1024,
    stream: false,
    messages: [
      {
        role: "user",
        content: [
          { type: "text", text: userPrompt.trim() || DEFAULT_PROMPT },
          {
            type: "image_url",
            image_url: { url: `data:image/png;base64,${b64}`, detail: "auto" },
          },
        ],
      },
    ],
  };
  const resp = await fetch(LLAMA_URL, {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(body),
  });
  if (!resp.ok) throw new Error(`llama ${resp.status}: ${await resp.text()}`);
  const json = await resp.json();
  return json?.choices?.[0]?.message?.content?.trim() ?? "";
}

async function captureRegion(region) {
  const cap = await rpc("capture", region
    ? { scope: "region", region }
    : { scope: "screen" });
  if (!cap.ok) throw new Error(cap.error?.message || "capture failed");
  return cap.result;
}

function parseLocate(text) {
  const m = /(-?\d+(?:\.\d+)?)\s+(-?\d+(?:\.\d+)?)\s+(-?\d+(?:\.\d+)?)/.exec(text || "");
  if (!m) return null;
  const px = Number(m[1]);
  const py = Number(m[2]);
  const zoom = Number(m[3]);
  if (!Number.isFinite(px) || !Number.isFinite(py) || !Number.isFinite(zoom)) return null;
  if (px < 0 || px > 1 || py < 0 || py > 1) return null;
  return { px, py, zoom };
}

async function locateInImage(png, userPrompt) {
  return await askRealImage(png, userPrompt);
}

export async function locateElement({
  target,
  region,
  maxIterations = LOCATE_MAX_ITER,
}) {
  if (!target) throw new Error("locate: target required");

  const screen = await captureRegion(null);
  // capture(scope:"screen") 返回的是虚拟屏: x/y 为虚拟原点(副屏在主屏左/上方时为负),
  // width/height 为虚拟屏尺寸。所有 clamp 必须用虚拟屏边界, 不能用 [0, winW]/[0, winH]。
  const vx = screen.x ?? 0;
  const vy = screen.y ?? 0;
  const winW = screen.width;
  const winH = screen.height;
  const maxX = vx + winW;
  const maxY = vy + winH;

  // 状态 = center (cx, cy) + region 尺寸 (rw, rh)。
  // 只维护 center + width/height, 不维护框架左上角。
  // 初始状态 = 全屏 (用户: 初始一定是全屏)
  let rw = winW
  let rh = winH
  let cx = vx + winW / 2
  let cy = vy + winH / 2
  if (region) {
    // region 参数只用于初始化 center; 尺寸仍从全屏起步
    cx = clamp(region.x + region.w / 2, vx, maxX)
    cy = clamp(region.y + region.h / 2, vy, maxY)
  }

  const user = buildLocatePrompt(target);
  let confirmed = 0;
  let iterations = 0;
  const out = { x: cx, y: cy, ok: true, confirmed: false, trace: [] };

  // 越界校验: 把算出来的 rect 与屏幕比较, 斩断超出部分,
  // 然后按斩断后的新 region 重新计算 center/宽高, 回写状态。长宽比改了就改了。
  const clampRectToScreen = (x, y, w, h) => {
    let x2 = x + w
    let y2 = y + h
    if (x < vx) x = vx
    if (y < vy) y = vy
    if (x2 > maxX) x2 = maxX
    if (y2 > maxY) y2 = maxY
    return { x: Math.round(x), y: Math.round(y), w: Math.round(x2 - x), h: Math.round(y2 - y) }
  }

  for (let i = 0; i < maxIterations; i++) {
    iterations++;

    // 由 center + size 合成 rect → 越界斩断 → 用斩断后的 region 回写状态
    const rect = clampRectToScreen(cx - rw / 2, cy - rh / 2, rw, rh)
    cx = rect.x + rect.w / 2
    cy = rect.y + rect.h / 2
    rw = rect.w
    rh = rect.h

    if (!rect.w || !rect.h) break

    const sub = await captureRegion(rect);
    if (!sub.width || !sub.height) throw new Error("locate: empty caption");

    // 不插值: 原尺寸直接编码给 VL
    const bgra = Buffer.from(sub.data, "base64");
    const png = bgraToPng(sub.width, sub.height, bgra, { upscale: 0 });

    let ans = null;
    try {
      const text = await locateInImage(png, user);
      if (text && text.trim()) {
        const parsed = parseLocate(text);
        if (parsed) ans = parsed;
      }
    } catch {
      ans = null;
    }
    if (!ans) break;

    const { px, py, zoom } = ans;

    // 目标绝对坐标 = 框左上角 + 相对位置 —— 这是新的 center
    cx = clamp(rect.x + px * rect.w, vx, maxX)
    cy = clamp(rect.y + py * rect.h, vy, maxY)
    out.x = cx;
    out.y = cy;
    out.region = rect;
    out.trace.push({ i, px, py, zoom, rect: { ...rect }, cx: Math.round(cx), cy: Math.round(cy), rw: Math.round(rw), rh: Math.round(rh) })

    const saysCenter = Math.abs(px - 0.5) < 0.03 && Math.abs(py - 0.5) < 0.03;

    if (saysCenter) {
      // 缩得过小不可信: 低于下限拒绝确认, 转放大找回上下文
      if (rw > LOCATE_MIN_W || rw < LOCATE_FLOOR_W) {
        confirmed = 0
      } else {
        confirmed++
        if (confirmed >= LOCATE_CONFIRM) {
          out.confirmed = true
          break
        }
      }
    } else {
      confirmed = 0
    }

    // 缩放: 按 zoom 符号 — >1 放大 1.5x, <1 缩进 0.5x (用户: 二选一)。
    // 不做任何比例强制, 由越界斩断兜底。低于下限只放大, 不许再缩。
    let z = zoom >= 1 ? LOCATE_ZOOM_OUT : LOCATE_ZOOM_IN
    if (rw <= LOCATE_FLOOR_W && z < 1) z = LOCATE_ZOOM_OUT
    rw = rw * z
    rh = rh * z
  }
  out.iterations = iterations;
  return out;
}