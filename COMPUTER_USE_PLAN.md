# Computer Use — opencode native tool (Qwen3-VL via llama.cpp)

## 架构总览

```
opencode (任意模型，可单文本)
 └─ TS plugin「原生工具」──HTTP──► node middleware (进程1)
                                    ├─► llama-server.exe (进程2, Qwen3-VL, OpenAI-compatible)
                                    └─► pure C controller (进程3, Win32) ← 裸 TCP JSON-RPC
 C 必须与游戏同 session + 交互桌面 (Winsta0\Default)
网络走 loopback (127.0.0.1 ↔ 127.0.0.2)，跨 session 可达；只有 GDI 捕获与输入绑桌面
```

## 端口（连续高位段，loopback）
| 段 | 进程 | 协议 | 绑定 |
|----|------|------|------|
| 31000 | llama-server.exe | HTTP (OpenAI compatible) | 127.0.0.1 |
| 31001 | node middleware | HTTP (收 plugin 转发) | 127.0.0.2 |
| 31002 | pure C controller | 裸 TCP (长度前缀帧 + JSON-RPC) | 127.0.0.2 |

## 依赖取舍
- C 只依赖 Win32 (user32/gdi32/ws2_32)
- 截图：`GetDC(0) + BitBlt` → 原始 BGRA + 帧头
- PNG 编码放 node（Node 内置 zlib 手写 PNG，零第三方库）→ 再调 llama
- 输入：`SendInput`（绝对 MOVE / 相对 MOVE 增量 / 点击 / 下抬 / 滚轮 / keybd_event 键盘、组合）
- 起手 `SetProcessDPIAware()`，保证 GetCursorPos 与 BitBlt 像素一致

## 方法命名（1:1 → 未来 MCP tool 名）
`screen_info` / `screenshot`(scope: screen|window|region, prompt, append) / `screenshot_prompt`
`mouse_pos` / `mouse_move` / `mouse_move_delta` / `mouse_click` / `mouse_down` / `mouse_up`
`mouse_drag` / `mouse_wheel` / `mouse_recenter` / `mode_set`
`key_press` / `key_combo` / `key_type` / `clipboard_get` / `clipboard_set`
`window_focus` / `window_list` / `foreground` / `confirm_move`

## 开发约定
- 路径一律优先相对路径，能相对就相对
- C 端一个功能一个功能慢慢实现，每完成一个可独立验证
- 传输预留 mock 开关（无 C 时 node 可离线测试）

## Todo / 里程碑
- [x] 0 规划文档 + 目录骨架（本文档）
- [x] 1 协议文档 protocol.md（JSON-RPC 方法名 = 未来 MCP 工具）
- [x] 2 C: screen_info / mouse_pos
- [x] 3 C: capture 截图（BitBlt → BGRA 帧）
- [x] 4 C: 输入（绝对/相对移动、点击、下/抬、滚轮、键盘与组合）
- [x] 5 C: TCP 帧服务器 + JSON-RPC 派发
- [x] 6 C: clipboard / window_focus / 自检（BitBlt 测试 + 前台标题）
- [x] 7 node: HTTP 服务 + llama 客户端 + PNG 编码
- [x] 8 plugin: 全部工具定义 + HTTP wrapper（25 个工具，前缀 `wannaknow_computer_use_`，已装入全局插件目录）
- [ ] 9 最小可玩端到端（截图 → VL → 操作 → 校验）
- [ ] 10 补充：多显示器映射、每屏 DPI、region/窗口截图、相对旋转 + recenter、confirm_move guardrail、mock 离线测试
  - 其中鼠标映射已修（2026-12-02）：绝对移动补 `MOUSEEVENTF_VIRTUALDESK`，否则归一化坐标只落在主屏；其余（每屏 DPI、region/窗口截图等）仍待做
  - key_type Unicode 已修（2026-12-02）：改走 `KEYEVENTF_UNICODE`，中文可打（记事本联调验过）；剪贴板/窗口标题早就是 W 版，只改了 `input.c` 两处 `VkKeyScanA` + build 加 `/DUNICODE /D_UNICODE`
  - 定义进源码（2026-12-02）：`UNICODE` / `_UNICODE` 从 `build.bat` 移到 `controller/cu.h`（每 TU 第一行 include），另 `LoadLibraryA` → `LoadLibraryW`；编译期 `selftest.c` 有 `#ifndef UNICODE #error` 兜底
  - hwnd 窗口套件已修（2026-12-02）：`window_list` / `foreground` 扩展为完整记录（hwnd/title/class/pid/rect/visible/minimized/maximized）；新增 `window_info` / `window_find` / `window_move` / `window_minimize` / `window_maximize` / `window_restore` / `window_close`，`window_focus` 接受 hwnd；未知 hwnd 回 `-32000` 点名，聚焦失败不再静默 ok；联调只对自己开的记事本做过 focus/move/minimize/restore/maximize/close，全部通过
  - UI Automation 评估（2026-12-02，未做）：UIA 是另一层需求——窗口*内部*的控件（按钮/文本框按 Name/AutomationId 找、Invoke/Value pattern 操作），对窗口级操作（枚举/移动/最小化）没有帮助，反而更慢（全屏扫几千个元素，`EnumWindows` 约 2ms）、不懂虚拟桌面、且要新引 COM（ole32 + UIAutomationCore），违背 controller「只依赖 user32/gdi32/ws2_32」的约束。等哪天需要点窗口里的某个按钮、而截图+坐标点不下去时再考虑；那时应是独立的一层，不是往现有 Win32 套件里塞

## 当前进行中（2026-08-08）
- plugin 已就绪：`~/.config/opencode/plugins/computer-use.ts`，等重启 opencode 生效
- node 中间件可启动：`start-all.bat` = controller(31002) + llama(31000) + middleware(31001)
- 待完成步骤：
  1. 重启 opencode 加载 plugin
  2. 在交互桌面跑 `start-all.bat`
  3. 验证 `wannaknow_computer_use_health` → `wannaknow_computer_use_screen_info` → `wannaknow_computer_use_screenshot_description` → 真实输入操作

## 已知问题记录
- 刚修复：index.mjs 曾 import `askWithVision`，vision.mjs 实际导出 `captureWithVision`，已改名对齐并过 `node --check`