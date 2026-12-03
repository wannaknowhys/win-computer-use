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
- `clipboard_get` ✅ → `{ ok, text }`（`CF_UNICODETEXT`，UTF-8 往返）
- `clipboard_set` ✅ params `{ text }` → `{ ok: true }`（`CF_UNICODETEXT`，UTF-8 往返）
- `window_list` ✅ → `[ { hwnd, title, class, pid, rect: {x,y,w,h}, visible, minimized, maximized } ]`（只含可见且有标题的顶层窗口）
- `window_focus` ✅ params `{ hwnd }` 或 `{ title }` → `{ ok: true }`；hwnd 优先于 title。失败回 `{ ok: false, error }`（聚焦后校验前台窗口，不再静默报 ok）
- `window_info` ✅ params `{ hwnd }` → 完整一条记录；未知 hwnd 回 JSON-RPC `-32000`，message 点名该 hwnd
- `window_find` ✅ params `{ title?, class?, pid?, visible? }` → `[记录...]`；title 为不区分大小写的子串，class 为不区分大小写的精确类名，pid 精确，visible 精确匹配；不传过滤条件时不过滤（会含不可见/无标题窗口）
- `window_move` ✅ params `{ hwnd, x, y, w?, h? }` → `{ ok: true, rect }`（w/h 不传或 ≤0 保持当前尺寸；最小化/最大化窗口先恢复再移动；返回移动后的实际 rect）
- `window_minimize` / `window_maximize` / `window_restore` ✅ params `{ hwnd }` → `{ ok: true, minimized, maximized }`（执行后校验状态，未变则报错）
- `window_close` ✅ params `{ hwnd }` → `{ ok: true }`（只发 `WM_CLOSE`，礼貌关闭，程序可能弹保存提示；不强制杀进程）
- `foreground` ✅ → 完整一条记录
- hwnd 参数：JSON 数字或数字字符串（十进制或 `0x` 十六进制）。未知 hwnd 的查询/操作回 `-32000`（message 含 hwnd）；`window_focus` 失败回 `{ ok: false, error }`。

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
- 编译：`UNICODE` / `_UNICODE` 定义在源码里（`controller/cu.h`，每个用到 Win32 的 TU 第一行 include 它），`build.bat` 不再传 `/DUNICODE /D_UNICODE`；`cu.h` 还集中了 `_WIN32_WINNT`（0x0601）与 `WIN32_LEAN_AND_MEAN`。`LoadLibraryA("user32.dll")` 已改 `LoadLibraryW(L"user32.dll")`（同一 DLL、纯 ASCII 字面量，行为不变；`GetProcAddress` 的名字参数本来就是 ANSI，不变）。
- 窗口寻址：优先用 hwnd（精确）；title 子串只在 `window_focus` / `window_find` 里作模糊查找，同名窗口会撞车（实测当时就有两个「无标题 - 记事本」）。`window_focus` 用 AttachThreadInput 绕前台锁，成功后校验 `GetForegroundWindow()`。