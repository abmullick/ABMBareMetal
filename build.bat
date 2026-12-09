@echo off
setlocal
cd /d "%~dp0"

where cl >nul 2>nul
if errorlevel 1 (
  echo ERROR: cl.exe was not found.
  echo Run this script from "x64 Native Tools Command Prompt for VS 2022/2026".
  exit /b 1
)

if not exist build mkdir build
cl /nologo /std:c11 /W4 /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /D_WIN32_WINNT=0x0A00 /D_CRT_SECURE_NO_WARNINGS ^
  /O2 /utf-8 /Fe:build\ABMSystemExplorer.exe src\main.c src\wmi_inventory.c src\cpu_info.c src\gpu_info.c src\storage_info.c src\performance_tuning.c src\advanced_tuning.c src\performance_advisor.c src\gpu_telemetry.c src\gpu_vendor_telemetry.c src\cpu_telemetry.c ^
  /link /SUBSYSTEM:WINDOWS comctl32.lib comdlg32.lib advapi32.lib user32.lib gdi32.lib ole32.lib oleaut32.lib wbemuuid.lib dxgi.lib dxguid.lib powrprof.lib psapi.lib pdh.lib

if errorlevel 1 (
  echo.
  echo Build failed.
  exit /b 1
)

echo.
echo Build successful: build\ABMSystemExplorer.exe
endlocal
