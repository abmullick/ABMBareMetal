@echo off
setlocal
cd /d "%~dp0"

where cl >nul 2>nul
if errorlevel 1 (
  echo ERROR: cl.exe was not found.
  echo Run from an x64 Native Tools Command Prompt for Visual Studio.
  exit /b 1
)

if not exist artifacts\native\x64 mkdir artifacts\native\x64
cl /nologo /std:c11 /LD /O2 /utf-8 /W4 /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /D_WIN32_WINNT=0x0A00 /D_CRT_SECURE_NO_WARNINGS /DABM_NATIVE_BRIDGE_EXPORTS /EHsc /Ithird_party\ADLX /Ithird_party\IGCL\include ^
  /Fo:artifacts\native\x64\ ^
  /Fe:artifacts\native\x64\ABMSystemTelemetry.dll ^
  native\telemetry_bridge.c src\gpu_info.c src\storage_info.c src\gpu_telemetry.c src\gpu_vendor_telemetry.c ^
  /link dxgi.lib dxguid.lib pdh.lib psapi.lib powrprof.lib ole32.lib oleaut32.lib wbemuuid.lib

if errorlevel 1 (
  echo.
  echo Native telemetry bridge build failed.
  exit /b 1
)

echo.
echo Native telemetry bridge built: artifacts\native\x64\ABMSystemTelemetry.dll
endlocal
