@echo off
setlocal
pushd %~dp0

rem 1) Pure-C controller (interactive session: run this logged-in on the desktop the game uses)
start "controller" ".\controller\controller.exe" --port 31002


popd
endlocal
echo Started: controller.exe
