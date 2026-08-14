@echo off
setlocal
pushd %~dp0


rem 3) node middleware on 127.0.0.2:31001
start "middleware" cmd /k "node .\node\index.mjs"

popd
endlocal
echo Started: node middleware
