@echo off
setlocal
pushd %~dp0

set VCVARS=
where cl >nul 2>nul && goto :compile

if exist "%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" (
    for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set VCVARS=%%i\VC\Auxiliary\Build\vcvars64.bat
)
if not defined VCVARS if exist "%VSINSTALLDIR%\VC\Auxiliary\Build\vcvars64.bat" set VCVARS=%VSINSTALLDIR%\VC\Auxiliary\Build\vcvars64.bat
if not exist "%VCVARS%" (
    echo cl.exe not found. Open an "x64 Native Tools" Developer Prompt, or install VS C++ workload.
    popd
    exit /b 1
)
call "%VCVARS%" >nul

:cl
cl /nologo /W3 /O2 /std:c17 /D_CRT_SECURE_NO_WARNINGS /DUNICODE /D_UNICODE ^
   /Fe:controller.exe json.c ops.c rpc.c capture.c input.c win.c main.c ^
   /link /manifest:embed /manifestuac:"level='requireAdministrator' uiAccess='false'" ^
   ws2_32.lib user32.lib gdi32.lib
cl /nologo /W3 /O2 /std:c17 /D_CRT_SECURE_NO_WARNINGS /DUNICODE /D_UNICODE ^
   /Fe:selftest.exe json.c ops.c rpc.c capture.c input.c win.c selftest.c ^
   ws2_32.lib user32.lib gdi32.lib
popd
endlocal