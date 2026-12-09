@echo off
setlocal
cd /d "%~dp0"

where cl >nul 2>nul
if errorlevel 1 (
  echo ERROR: cl.exe was not found.
  echo Run from an x64 Native Tools Command Prompt for Visual Studio.
  exit /b 1
)
if not exist third_party\ADLX\SDK\Include\IPerformanceMonitoring3.h (
  echo ERROR: AMD ADLX SDK checkout missing.
  exit /b 1
)
if not exist third_party\IGCL\include\igcl_api.h (
  echo ERROR: Intel IGCL SDK checkout missing.
  exit /b 1
)
if not exist artifacts\native\x64 mkdir artifacts\native\x64

cl /nologo /std:c11 /LD /O2 /utf-8 /W4 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 /D_CRT_SECURE_NO_WARNINGS /DABM_NATIVE_BRIDGE_EXPORTS /EHsc /Ithird_party\ADLX /Ithird_party\IGCL\include ^
  /Fo:artifacts\native\x64\ ^
  /Fe:artifacts\native\x64\ABMSystemTelemetry.dll ^
  native\telemetry_bridge.c native\amd_adlx_provider.cpp native\intel_igcl_provider.cpp ^
  third_party\ADLX\SDK\ADLXHelper\Windows\Cpp\ADLXHelper.cpp third_party\ADLX\SDK\Platform\Windows\WinAPIs.cpp ^
  third_party\IGCL\Source\cApiWrapper.cpp ^
  src\wmi_inventory.c src\gpu_info.c src\storage_info.c src\gpu_telemetry.c src\gpu_vendor_telemetry.c ^
  src\performance_advisor.c src\performance_tuning.c src\advanced_tuning.c src\cpu_telemetry.c ^
  /link dxgi.lib dxguid.lib pdh.lib psapi.lib powrprof.lib ole32.lib oleaut32.lib wbemuuid.lib

if errorlevel 1 (
  echo.
  echo Native telemetry bridge build failed.
  exit /b 1
)
echo.
echo Native telemetry bridge built: artifacts\native\x64\ABMSystemTelemetry.dll

rem Keep the managed app's Release output ready to run; no manual DLL copy needed.
set "MANAGED_OUTPUT=managed\ABMSystemExplorer\bin\x64\Release\net10.0-windows"
if not exist "%MANAGED_OUTPUT%" mkdir "%MANAGED_OUTPUT%"
copy /Y "artifacts\native\x64\ABMSystemTelemetry.dll" "%MANAGED_OUTPUT%\ABMSystemTelemetry.dll" >nul
if errorlevel 1 (
  echo ERROR: Native bridge built, but could not copy it to %MANAGED_OUTPUT%.
  exit /b 1
)
echo Native telemetry bridge copied to: %MANAGED_OUTPUT%\ABMSystemTelemetry.dll
endlocal
