@echo off
setlocal
pushd %~dp0

rem 1) Pure-C controller (interactive session: run this logged-in on the desktop the game uses)
start "controller" ".\controller\controller.exe" --port 31002

rem 2) llama-server (Qwen3-VL) via the dedicated script
call ".\start-llama.bat"

rem 3) node middleware on 127.0.0.2:31001
start "middleware" cmd /k "node .\node\index.mjs"

popd
endlocal
echo Started: controller.exe, llama-server, node middleware
