# ABM System Explorer

A Windows 11 system-inventory and safe performance-tuning utility. The existing native C/Win32 application remains intact while a hybrid C#/.NET desktop architecture is introduced alongside it.

## Current implementation

- Native Win32 desktop window with a dark, custom-drawn interface
- Scrollable inventory panel with mouse-wheel and scrollbar navigation
- System name and CPU architecture
- CPU model, vendor, family/model/stepping and logical processor count
- Physical core/package/NUMA topology and L1/L2/L3 cache descriptors where Windows reports them
- CPU feature flags including SSE2, SSE4.2, AES-NI, AVX/AVX2, BMI and SHA extensions
- Live total CPU utilization sampled once per second
- DXGI enumeration of graphics adapters and desktop outputs
- GPU vendor/device IDs, adapter type and dedicated/shared memory
- Windows edition, release and build (registry-backed)
- Manufacturer, system model, motherboard and BIOS strings (registry-backed)
- Physical and virtual memory totals and availability
- System uptime
- Primary display adapter and active display mode
- Mounted-volume labels, filesystems, volume serials, capacity, free and available space\n- Physical-drive bus type, product/vendor identifiers, firmware revision and reported capacity\n- Volume-to-physical-disk mapping where Windows exposes volume extents\n- Fixed-drive capacity and free space
- WMI inventory for physical RAM modules, motherboard, BIOS, video controllers, physical disks and network adapters
- Plug-and-play device inventory
- Safe Windows power-plan tuning: High performance, Balanced and Power saver\n- Previous power plan can be restored during the application session
- Advanced CPU policy controls: energy-performance preference (EPP), processor boost mode and CPU core-parking thresholds
- CPU Responsive, CPU Balanced and Max Sustained CPU presets, with original AC-policy values restorable during the application session
- Hardware-aware Optimization Advisor with rolling 30-second CPU sampling, measured physical-memory pressure, commit-charge monitoring and volume free-space checks
- Process-level attribution: top five CPU-consuming and memory-consuming processes, plus top five process I/O transfer rates (read/write MB/s), PID and working-set size\n- Physical-disk telemetry through Windows PDH counters: active time, average transfer latency, queue length and read/write throughput; storage contention is flagged only when multiple indicators agree
- CPU saturation recommendations identify a consistently dominant process where measurable, otherwise flag distributed or transient load; inaccessible protected processes may be omitted
- GPU engine activity through Windows GPU Engine performance counters and per-adapter local/non-local video-memory budget usage through DXGI
- Top five per-process GPU engine consumers, parsed from Windows GPU Engine counter instances by PID; engine percentages are summed across engines and can exceed 100%, and are not VRAM usage\n- Optional NVIDIA GPU temperature and graphics/memory clock snapshots through dynamically loaded NVML (`nvml.dll`); no NVIDIA SDK or link-time dependency is required. Readings are explicitly unavailable when the vendor library/device does not expose them, and NVML device ordering is not assumed to match DXGI adapter ordering.
- CPU current-frequency snapshots through Windows processor power information; frequency is not treated as proof of thermal throttling
- ACPI thermal-zone readings from WMI ROOT\\WMI where firmware exposes them, explicitly labelled as zone temperatures and never as CPU package temperature\n- Explicit reporting when reliable CPU package temperature and throttle-reason telemetry are unavailable\n- GPU memory-pressure recommendations distinguish dynamic memory budgets from physical VRAM capacity; no blanket Windows-service disabling
- Advisor confidence notes, workload-specific guidance and recommendations-only operation; no automatic optimisation changes
- Advanced processor tuning modifies AC power settings only; battery/DC settings are left untouched\n- Changes require explicit confirmation; no CPU/GPU overclocking, voltage, registry or firmware modifications\n- Refresh and text-report export

## Hybrid .NET desktop (active integration)

A new WPF desktop project is being introduced under `managed/ABMSystemExplorer` using .NET 10 for Windows. This is an incremental migration: the existing C/Win32 executable and its inventory, tuning and advisor modules remain available and are not replaced by this initial shell.

The managed application currently includes:
- A dark WPF dashboard, optimization advisor and power-tuning pages
- A baseline Win32 provider using `GetSystemTimes` and `GlobalMemoryStatusEx`
- Interval-based process CPU share and working-set measurements
- A versioned C ABI in `native/` that exposes existing native collectors to .NET
- DXGI adapter/output inventory, GPU engine activity, per-process GPU engine attribution and video-memory budgets
- Optional NVIDIA NVML temperature and graphics/memory clock snapshots when `nvml.dll` is available
- AMD ADLX provider for GPU utilization, GPU/hotspot temperatures, clocks, power, fan speed and VRAM where the installed AMD driver exposes them
- Intel IGCL provider for GPU/memory/media frequencies, GPU/global/memory temperatures and driver-reported throttle flags where supported
- Physical-drive and mounted-volume inventory from the existing Win32 storage collector
- Existing native Optimization Advisor measurements and recommendations, sampled at one-second intervals
- Windows power-plan switching and advanced AC CPU policies (EPP, boost and core parking), with confirmation and in-session restore
- Hardware diagnostics text export for user-run validation

The vendor providers use the official AMD ADLX and Intel IGCL SDK interfaces. The Windows build workflow checks out the public SDK source trees to compile the provider adapters; the SDK source itself is not bundled into the app. At runtime, ADLX is loaded through the AMD helper, and IGCL uses its driver-installed ControlLib runtime plus Level Zero components. Telemetry remains read-only. Missing runtime, unsupported sensors, driver limitations and unavailable values are explicitly reported.

The native bridge is x64 and dynamically loaded. The WPF app remains usable with managed CPU/memory telemetry if the bridge or vendor runtime is missing. Intel IGCL telemetry requires a supported 64-bit Intel graphics driver and its Level Zero runtime components. AMD ADLX metrics require a supported AMD GPU/driver. No AMD/Intel metrics are fabricated when hardware or drivers do not expose them.

Build the integrated desktop application on Windows from an x64 Native Tools Command Prompt after checking out the AMD ADLX and Intel IGCL SDKs into `third_party/ADLX` and `third_party/IGCL`:
```bat
build-native-bridge.bat
dotnet build managed/ABMSystemExplorer/ABMSystemExplorer.csproj --configuration Release
```

The GitHub Actions workflow checks out the SDKs, builds the native bridge, compiles the WPF project and uploads the integrated x64 desktop artifact. CI compilation does not replace runtime testing on physical AMD/Intel hardware.
## Validate on a physical Windows PC

The CI workflow proves that the x64 native bridge and WPF application compile. It cannot prove that a specific PC exposes every sensor. For a real hardware check:

1. Open the latest successful **.NET Windows desktop build** workflow run and download the `ABMSystemExplorer-hybrid-x64` artifact.
2. Extract the artifact to a local folder and run `ABMSystemExplorer.exe` on Windows 10/11 x64.
3. Keep the app open for at least 30 seconds so the one-second Optimization Advisor sample window can populate.
4. Check the Dashboard for the AMD/Intel/NVIDIA rows that the installed drivers expose.
5. Open **Optimization Advisor** and **Power Tuning**. Power controls are opt-in and require confirmation; do not apply a profile unless you intend to change the active Windows policy.
6. Use **Export hardware diagnostics** and inspect the text report before sharing it. The report may contain hardware model, adapter, drive and process details; redact anything you do not want to disclose.
7. For a direct native-provider test, open 64-bit PowerShell in the extracted artifact folder and run `powershell -ExecutionPolicy Bypass -File .\\Test-HardwareTelemetry.ps1`. The script exercises the native ABI, DXGI/storage collectors, PDH/NVML/ADLX/IGCL telemetry, advisor sampling and read-only power-policy queries. It does not apply any tuning profile. It writes a timestamped report in the current folder.

A successful CI build is not a hardware runtime test. The diagnostic export is the validation handoff for a PC that the developer cannot physically access.

## Build

Requirements:

- Windows 10/11 x64
- Visual Studio Build Tools with the Desktop development with C++ workload
- Windows SDK

Open **x64 Native Tools Command Prompt** and run:

```bat
build.bat
```

The executable is created at `build\ABMSystemExplorer.exe`.

## Notes and limitations

This is an actively developing foundation. Some hardware properties are not exposed consistently by every PC or driver. Registry-backed firmware and motherboard strings may be blank or generic. The current report export is plain text. HTML/JSON export will be added in a later iteration. Advanced CPU tuning uses documented Windows processor power-policy settings; availability and behaviour vary by CPU, firmware, Windows build and active power plan. Unsupported settings are reported rather than force-written. WMI properties depend on the Windows provider and device firmware; missing properties are omitted.

Hardware inventory remains read-only. The optional Performance tuning page can switch the active Windows power plan after confirmation. High performance can increase power consumption, heat and fan noise; it does not overclock hardware. No registry, voltage, clock or firmware settings are modified.

## Planned modules

- Trustworthy CPU package temperature and thermal throttle-reason telemetry where vendor/platform interfaces expose them (planned)
- SMART health, NVMe health logs and drive temperatures where supported\n- Partition layout and detailed storage topology
- Network adapters, IP configuration and link status
- USB, audio, Bluetooth and peripheral enumeration
- Additional platform-specific sensor telemetry where supported by vendor interfaces
- JSON and styled HTML reports
- Driver inventory and diagnostics
