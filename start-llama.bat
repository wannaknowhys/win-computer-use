@echo off
setlocal
pushd %~dp0
cd llama

start "llama-server" ".\llama-server.exe" ^
  -m        "..\Qwen3-VL-2B-Instruct-Q4_K_M.gguf" ^
  --mmproj  "..\mmproj-F16.gguf" ^
  --host    127.0.0.1 ^
  --port    31000 ^
  -c        8192 ^
  -t        16 ^
  -tb       16 ^
  -ngl      0 ^
  -b        512 ^
  -ub       512 ^
  --temp    0.2 ^
  -n        1536 ^
  --image-min-tokens 1024 ^
  --parallel 1

popd
endlocal