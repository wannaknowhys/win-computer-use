# 视觉定位协议 — locate (迭代式收敛)

## 动机

Qwen3-VL-2B 对"整屏里点某个小按钮"的绝对像素坐标不可靠(实测多次给出矛盾坐标)。
改为**迭代逼近**:模型每轮只看当前 region 的图像,回答目标在 region 内的相对百分比,
我们把 region 缩到目标周围继续问,直到模型回复"在正中"停止。误差随迭代收敛到按钮大小。

## 对外接口(plugin tool)

`wannaknow_computer_use_locate` params:
- `target: string` 必填,要定位的元素描述(如 `"隧洞遗器推荐的进入按钮"`)
- `x?`,`y?`,`w?`,`h?` 初始扫描 region(默认整屏)

返回(格式化文本):
```txt
## locate
- name: <target>
- x: <绝对像素 x>
- y: <绝对像素 y>
- region: <最终 region {x,y,w,h}>
- iterations: <收敛所用轮数>
- screen: {width,height}
```

## Middleware HTTP

`POST 127.0.0.2:31001/locate`
```json
{ "target": "...", "x": 0, "y": 0, "w": 1920, "h": 1080, "max_iterations": 12 }
```
成功 → `{ ok: true, x, y, width, height, region: {x,y,w,h}, iterations, confirmed: true }`
失败(超限/不可解析)→ `{ ok: false, error }`

## 每轮循环

1. 对当前 region 截图(参数传给 C 端 `capture {scope: region, region}`)
2. PNG 编码(复用现有 png.mjs)
3. 发 LLM(VL),系统注入固定 prompt(英文精度更高):
   > Reply ONLY as one line with three space-separated numbers: `px py zoom`
   > px, py = relative position of the CENTER of target `<target>` within this image (0..1, top-left origin)
   > zoom = factor to scale this view for a closer look: 1 = keep, <1 = zoom in (e.g. 0.6), >1 = zoom out (1.5)
   > If the target already fills the view at dead center, reply `0.5 0.5 1`
4. 解析三数 → (px, py, zoom)
5. 收敛判定: `|px-0.5|<0.03 && |py-0.5|<0.03 && |zoom-1|<0.15`
   - 若命中,`confirmed++`,否则 `confirmed=0`
   - `confirmed>=2` → 结束,最终 coords = region 中心
6. 未收敛:新 region 中心移到当前图 (px,py) 视点,尺寸按 `zoom` 缩放:
   `newW = w*zoom`, `newH = h*zoom`, 中心= (x+px*w, y+py*h), 越界 clamp 到虚拟屏
7. `max_iterations` 内未收敛 → 返回最后 region 中心;`confirmed` 标记分级

## 收敛规则细节
- zoom clamp 到 `[0.35, 4]`, region 尺寸 clamp 到 `[24px, 虚拟屏尺寸]`
- 解析失败(非数字/越界)→ 保持该轮不变,直接跳下一轮(不拉大 region)
- 结束坐标 = 最后 region 的**中心像素绝对坐标**(物理像素,与截图/鼠标 1:1)

## 为什么抽象成 tool
定位是高频能力,模型不应每次现写多轮调度;封装后:
- 模型只调一次拿坐标 → 再 `mouse_move`/`mouse_click`/`mouse_drag`
- 便于将来 MCP 化(映射为 `locate`)
- 与 `screenshot_description`(看全图)互补:`locate` 负责"找点", `screenshot` 负责"看"

## 依赖
- controller `capture` 已支持 `scope: region` ✅
- png.mjs `bgraToPng` 现有 ✅
- vision.mjs 新增 `locateElement`(底层复用 `ask` 与 rpc capture)
- index.mjs 新增 `/locate` 路由
- plugin tool.ts 新增 `wannatuan_computer_use_locate`
- 需要时接 node 层加 unit test: 对一个已知纯色块居中区域喂假图

## 后续可扩展
- `confirm_move` guardrail: locate 后先 `move` 再 `capture` 校验, 交给单独 tool
- window 捕获支持后,初始 region 可以是某窗口内部