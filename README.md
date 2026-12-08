# ABM System Explorer

A native Windows 11 system-inventory utility written in C using the Win32 API.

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
- Fixed-drive capacity and free space
- WMI inventory for physical RAM modules, motherboard, BIOS, video controllers, physical disks and network adapters\n- Plug-and-play device inventory\n- Refresh and text-report export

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

This is an actively developing foundation. Some hardware properties are not exposed consistently by every PC or driver. Registry-backed firmware and motherboard strings may be blank or generic. The current report export is plain text. HTML/JSON export will be added in a later iteration. WMI properties depend on the Windows provider and device firmware; missing properties are omitted.

The current build is a read-only inventory tool. It does not change system settings, install drivers, or write to firmware.

## Planned modules

- WMI inventory for RAM DIMMs, motherboard, BIOS, PnP devices, GPUs, disks and network adapters
- GPU temperature, clock and utilization telemetry through vendor-specific interfaces (planned)
- Physical disks, partitions, SMART health and temperatures where supported
- Network adapters, IP configuration and link status
- USB, audio, Bluetooth and peripheral enumeration
- Sensor telemetry where the hardware exposes it
- JSON and styled HTML reports
- Driver inventory and diagnostics
