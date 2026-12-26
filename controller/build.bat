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

:compile
cl /nologo /W3 /O2 /MT /GL /Gy /Gw /DNDEBUG /Brepro /std:c++17 /EHsc /D_CRT_SECURE_NO_WARNINGS /c uia.cpp
if errorlevel 1 (popd & exit /b 1)
cl /nologo /W3 /O2 /MT /GL /Gy /Gw /DNDEBUG /Brepro /std:c17 /D_CRT_SECURE_NO_WARNINGS ^
   /Fe:controller.exe json.c ops.c rpc.c capture.c input.c win.c main.c uia.obj ^
   /link /LTCG /OPT:REF /OPT:ICF /RELEASE /DEBUG:NONE /NOCOFFGRPINFO ^
   /manifest:embed /manifestuac:"level='requireAdministrator' uiAccess='false'" ^
   ws2_32.lib user32.lib gdi32.lib ole32.lib oleaut32.lib advapi32.lib windowscodecs.lib UIAutomationCore.lib
if errorlevel 1 (popd & exit /b 1)
cl /nologo /W3 /O2 /MT /GL /Gy /Gw /DNDEBUG /Brepro /std:c17 /D_CRT_SECURE_NO_WARNINGS ^
   /Fe:selftest.exe json.c ops.c rpc.c capture.c input.c win.c selftest.c uia.obj ^
   /link /LTCG /OPT:REF /OPT:ICF /RELEASE /DEBUG:NONE /NOCOFFGRPINFO ^
   ws2_32.lib user32.lib gdi32.lib ole32.lib oleaut32.lib advapi32.lib windowscodecs.lib UIAutomationCore.lib
if errorlevel 1 (popd & exit /b 1)
del /q *.obj 2>nul
popd
endlocal
