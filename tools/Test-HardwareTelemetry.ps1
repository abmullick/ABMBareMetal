[CmdletBinding()]
param(
    [string]$BridgePath = (Join-Path $PSScriptRoot "..\artifacts\native\x64\ABMSystemTelemetry.dll"),
    [string]$OutputPath = (Join-Path (Get-Location) ("ABM-Hardware-Test-{0:yyyyMMdd-HHmmss}.txt" -f (Get-Date)))
)

$ErrorActionPreference = "Stop"
$BridgePath = [IO.Path]::GetFullPath($BridgePath)
if (-not (Test-Path -LiteralPath $BridgePath)) {
    $candidates = @(
        (Join-Path $PSScriptRoot "ABMSystemTelemetry.dll"),
        (Join-Path $PSScriptRoot "..\managed\ABMSystemExplorer\bin\x64\Release\net10.0-windows\ABMSystemTelemetry.dll"),
        (Join-Path $PSScriptRoot "..\managed\ABMSystemExplorer\bin\Release\net10.0-windows\ABMSystemTelemetry.dll")
    )
    $found = $candidates | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
    if ($found) { $BridgePath = [IO.Path]::GetFullPath($found) }
}
if (-not (Test-Path -LiteralPath $BridgePath)) {
    throw "ABMSystemTelemetry.dll was not found. Build the desktop app first or pass -BridgePath."
}
if (-not [Environment]::Is64BitProcess) {
    throw "Run this test from 64-bit PowerShell. The native telemetry bridge is x64."
}

$interop = @'
using System;
using System.Runtime.InteropServices;

[StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
public struct AbmTelemetryRow {
    [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 128)] public string Key;
    [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 512)] public string Value;
}

public static class AbmNativeTest {
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    public static extern bool SetDllDirectory(string path);

    [DllImport("ABMSystemTelemetry.dll", CallingConvention = CallingConvention.Cdecl, EntryPoint = "ABM_NativeTelemetryAbiVersion")]
    public static extern uint AbiVersion();

    [DllImport("ABMSystemTelemetry.dll", CallingConvention = CallingConvention.Cdecl, EntryPoint = "ABM_CollectHardwareInventory")]
    public static extern int Hardware( [Out] AbmTelemetryRow[] rows, int capacity);

    [DllImport("ABMSystemTelemetry.dll", CallingConvention = CallingConvention.Cdecl, EntryPoint = "ABM_CollectGpuTelemetry")]
    public static extern int Gpu( [Out] AbmTelemetryRow[] rows, int capacity);

    [DllImport("ABMSystemTelemetry.dll", CallingConvention = CallingConvention.Cdecl, EntryPoint = "ABM_SampleAdvisor")]
    public static extern void SampleAdvisor();

    [DllImport("ABMSystemTelemetry.dll", CallingConvention = CallingConvention.Cdecl, EntryPoint = "ABM_CollectAdvisorReport")]
    public static extern int Advisor( [Out] AbmTelemetryRow[] rows, int capacity);

    [DllImport("ABMSystemTelemetry.dll", CallingConvention = CallingConvention.Cdecl, EntryPoint = "ABM_CollectPowerInfo")]
    public static extern int Power( [Out] AbmTelemetryRow[] rows, int capacity);

    [DllImport("ABMSystemTelemetry.dll", CallingConvention = CallingConvention.Cdecl, EntryPoint = "ABM_CollectAdvancedPowerInfo")]
    public static extern int AdvancedPower( [Out] AbmTelemetryRow[] rows, int capacity);
}
'@
Add-Type -TypeDefinition $interop
$null = [AbmNativeTest]::SetDllDirectory((Split-Path -Parent $BridgePath))

$report = [Collections.Generic.List[string]]::new()
$report.Add("ABM SYSTEM EXPLORER - HARDWARE RUNTIME TEST")
$report.Add("Generated: $([DateTimeOffset]::Now.ToString('o'))")
$report.Add("Computer: $env:COMPUTERNAME")
$report.Add("OS: $([Environment]::OSVersion.VersionString)")
$report.Add("PowerShell: $($PSVersionTable.PSVersion) / 64-bit: $([Environment]::Is64BitProcess)")
$report.Add("Bridge: $BridgePath")
$report.Add("")

function Add-Section([string]$Title, [scriptblock]$Action) {
    $report.Add("=== $Title ===")
    try {
        $rows = [AbmTelemetryRow[]]::new(256)
        $count = & $Action $rows
        if ($count -lt 0 -or $count -gt $rows.Length) { throw "Native collector returned invalid row count: $count" }
        if ($count -eq 0) { $report.Add("(No rows returned)") }
        for ($i = 0; $i -lt $count; $i++) {
            $report.Add(("{0}: {1}" -f $rows[$i].Key, $rows[$i].Value))
        }
        $report.Add("Result: PASS ($count rows)")
    } catch {
        $report.Add("Result: FAIL - $($_.Exception.GetBaseException().Message)")
    }
    $report.Add("")
}

try {
    $abi = [AbmNativeTest]::AbiVersion()
    $report.Add("Native ABI version: $abi")
    if ($abi -ne 1) { throw "Unsupported native ABI version $abi" }
    $report.Add("Bridge load: PASS")
} catch {
    $report.Add("Bridge load: FAIL - $($_.Exception.GetBaseException().Message)")
    $report | Set-Content -LiteralPath $OutputPath -Encoding UTF8
    throw "Native bridge could not be loaded. Report: $OutputPath"
}
$report.Add("")

Add-Section "Hardware inventory (DXGI / storage)" { param($r) [AbmNativeTest]::Hardware($r, $r.Length) }
Add-Section "GPU telemetry (PDH / NVML / AMD ADLX / Intel IGCL)" { param($r) [AbmNativeTest]::Gpu($r, $r.Length) }

$report.Add("=== Optimization advisor sampling ===")
try {
    1..12 | ForEach-Object {
        [AbmNativeTest]::SampleAdvisor()
        Start-Sleep -Seconds 1
    }
    $report.Add("Sampling: PASS (12 one-second samples)")
} catch {
    $report.Add("Sampling: FAIL - $($_.Exception.GetBaseException().Message)")
}
$report.Add("")
Add-Section "Optimization advisor report" { param($r) [AbmNativeTest]::Advisor($r, $r.Length) }
Add-Section "Windows power-plan read-only query" { param($r) [AbmNativeTest]::Power($r, $r.Length) }
Add-Section "Advanced CPU power-policy read-only query" { param($r) [AbmNativeTest]::AdvancedPower($r, $r.Length) }

$report.Add("=== Display adapters reported by Windows ===")
try {
    Get-CimInstance Win32_VideoController | ForEach-Object {
        $report.Add("Name: $($_.Name)")
        $report.Add("PNPDeviceID: $($_.PNPDeviceID)")
        $report.Add("DriverVersion: $($_.DriverVersion)")
        $report.Add("Status: $($_.Status)")
        $report.Add("")
    }
} catch {
    $report.Add("WMI query unavailable: $($_.Exception.Message)")
}

$report.Add("=== Runtime DLL presence ===")
@("ADLX.dll", "ADLX64.dll", "ControlLib.dll", "ze_loader.dll", "ze_intel_gpu64.dll", "nvml.dll") | ForEach-Object {
    $dllName = $_
    $present = $false
    foreach ($directory in ($env:PATH -split ";")) {
        if ($directory -and (Test-Path -LiteralPath (Join-Path $directory $dllName))) { $present = $true; break }
    }
    $report.Add("$dllName : $present (PATH lookup)")
}

$report.Add("")
$report.Add("This test is read-only. It does not change power plans, CPU policy, clocks, voltage, firmware, services or registry settings.")
$report | Set-Content -LiteralPath $OutputPath -Encoding UTF8
Write-Host "Hardware runtime test completed. Report: $OutputPath"
Write-Host "Review AMD ADLX / Intel IGCL sections for runtime and driver availability."
