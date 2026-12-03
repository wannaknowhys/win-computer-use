# Protocol — computer-use controller

传输层、JSON-RPC 方法名与参数。方法名与未来 MCP tool 名 1:1 对应。

## 传输

- 纯 C controller 监听裸 TCP（默认 `127.0.0.2:31002`）
- 每个请求/响应对 = 一个 frame：
  - 4 字节小端无符号长度（payload 字节数）
  - 随后 payload（UTF-8 JSON 文本）
- 请求为 JSON-RPC 2.0 单对象；响应按同一帧格式回写
- 大二进制（截图 BGRA）走独立方法返回，长度字段上限 256MB

## JSON-RPC 形状

请求：
```json
{ "jsonrpc": "2.0", "id": 1, "method": "screen_info", "params": {} }
```

响应：
```json
{ "jsonrpc": "2.0", "id": 1, "result": { ... } }
```

错误：
```json
{ "jsonrpc": "2.0", "id": 1, "error": { "code": -32601, "message": "method not found" } }
```

错误码：`-32700` parse error，`-32600` invalid request，`-32601` method not found，
`-32000` handler failed。

## 方法（当前实现 ✅ / 规划 ⏳）

### info
- `ping` ✅  → `"pong"`
- `screen_info` ✅ → `{ width, height, virtual_left, virtual_top, virtual_width, virtual_height, dpi, monitors }`

### cursor / mouse
- `mouse_pos` ✅ → `{ x, y }`（DPI 感知后的物理像素）
- `mouse_move` ⏳ params `{ x, y }` → `{ ok: true }`（绝对；经 `screen_info` 换算）
- `mouse_move_delta` ⏳ params `{ dx, dy }` → `{ ok: true }`（相对，游戏旋转用）
- `mouse_click` ⏳ params `{ button: "left"|"right"|"middle", x?, y?, count?: 1 }` → `{ ok: true }`
- `mouse_down` / `mouse_up` ⏳ params `{ button }` → `{ ok: true }`
- `mouse_drag` ⏳ params `{ x1, y1, x2, y2, button?, steps? }` → `{ ok: true }`
- `mouse_wheel` ⏳ params `{ delta: number, x?, y? }` → `{ ok: true }`
- `mouse_recenter` ⏳ params `{ x, y }` → `{ ok: true }`（相对模式回中）
- `mode_set` ⏳ params `{ mode: "absolute"|"relative" }` → `{ ok: true }`

### keyboard
- `key_press` ⏳ params `{ key: string, repeat?: number }` → `{ ok: true }`
- `key_down` / `key_up` ⏳ params `{ key: string }` → `{ ok: true }`
- `key_combo` ⏳ params `{ keys: ["ctrl","shift","a"] }` → `{ ok: true }`
- `key_type` ⏳ params `{ text: string }` → `{ ok: true }`（UTF-8 文本，走 `KEYEVENTF_UNICODE`，任意字符都能打，与键盘布局无关）

### capture
- `capture` ⏳ params `{ scope: "screen"|"window"|"region", window?: string, region?: {x,y,w,h} }`
  → `{ width, height, format: "bgra", data: <base64 或二进制帧> }`

### clipboard / window
- `clipboard_get` ⏳ → `{ text }`（`CF_UNICODETEXT`，UTF-8 往返）
- `clipboard_set` ⏳ params `{ text }` → `{ ok: true }`（`CF_UNICODETEXT`，UTF-8 往返）
- `window_list` ⏳ → `[ { title, hwnd } ]`
- `window_focus` ⏳ params `{ title }` → `{ ok: true }`
- `foreground` ⏳ → `{ title, hwnd }`

## 坐标系统
- 全链路 DPI 感知：`SetProcessDPIAware()` 后，截图 BitBlt 与 `GetCursorPos` 均为物理像素，1:1
- 绝对模式坐标 = 虚拟桌面坐标（多屏可负）
- 绝对移动的 SendInput 必须带 `MOUSEEVENTF_VIRTUALDESK`：否则 0..65535 只映射到主屏，副屏坐标会落在主屏上（见 input.c `send_mouse_move`）
- 相对模式增量不做坐标换算，原样透传 SendInput `MOUSEEVENTF_MOVE`

## 编码
- 线路协议是 UTF-8 JSON（JSON 解析器解 `\u` 转义、含代理对，输出原样透传 UTF-8 字节）。
- `key_type`：UTF-8 文本解成 UTF-16 后逐码元发 `KEYEVENTF_UNICODE`（`wVk=0`，down/up 各一次），不走键盘布局，中文与 astral 字符都能打；`'\n'` → Enter、`'\t'` → Tab、`'\r'` 跳过。
- `key_press` / `key_down` / `key_up` / `key_combo`：虚拟键路径（物理键），单字符名用 `VkKeyScanW` 查布局。
- 剪贴板：`CF_UNICODETEXT`，`clipboard_get` / `clipboard_set` 在 UTF-8 与 UTF-16 间换算。
- 窗口标题：`GetWindowTextW` 取标题、`_wcsnicmp` 子串匹配，查询先从 UTF-8 转 UTF-16。
- 编译：`build.bat` 加 `/DUNICODE /D_UNICODE`；无通用文本宏在用，`win.c` 的 `CF_UNICODETEXT` / `GetWindowTextW` 早就是 W 版，这次只改了 `input.c` 两处 `VkKeyScanA`（`resolve_key`、`input_type`）。