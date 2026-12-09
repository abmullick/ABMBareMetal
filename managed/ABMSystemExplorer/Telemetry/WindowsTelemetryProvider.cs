using System.Diagnostics;
using System.Runtime.InteropServices;

namespace ABM.SystemExplorer.Telemetry;

/// <summary>Baseline Windows telemetry. Vendor-specific sensors remain separate providers.</summary>
public sealed class WindowsTelemetryProvider : IHardwareTelemetryProvider
{
    private readonly object _sync = new();
    private ulong _lastIdle, _lastKernel, _lastUser;
    private bool _hasBaseline;

    public string Name => "Windows (Win32)";

    public ValueTask<HardwareSnapshot> CaptureAsync(CancellationToken cancellationToken = default)
    {
        cancellationToken.ThrowIfCancellationRequested();
        double? cpu = ReadCpu();
        var memory = new MemoryStatusEx { Length = (uint)Marshal.SizeOf<MemoryStatusEx>() };
        bool hasMemory = GlobalMemoryStatusEx(ref memory);

        var processes = Process.GetProcesses()
            .Select(p => ReadProcess(p))
            .Where(p => p is not null)
            .Cast<ProcessUsage>()
            .OrderByDescending(p => p.WorkingSetBytes)
            .Take(5)
            .ToArray();

        var diagnostics = new List<string>
        {
            "CPU utilization is sampled from GetSystemTimes.",
            "Process CPU percentages are intentionally omitted until a reliable interval baseline is available.",
            "Temperature and clock sensors are supplied by optional vendor providers; absence is not interpreted as zero."
        };

        var sensors = new[]
        {
            new SensorReading("CPU", "Package temperature", null, "°C", "Not available from the generic Windows provider", Name)
        };

        var snapshot = new HardwareSnapshot(
            DateTimeOffset.Now,
            cpu,
            hasMemory ? memory.TotalPhysical : null,
            hasMemory ? memory.AvailablePhysical : null,
            processes,
            sensors,
            diagnostics);
        return ValueTask.FromResult(snapshot);
    }

    private double? ReadCpu()
    {
        if (!GetSystemTimes(out var idle, out var kernel, out var user)) return null;
        ulong i = ToUInt64(idle), k = ToUInt64(kernel), u = ToUInt64(user);
        lock (_sync)
        {
            if (!_hasBaseline)
            {
                _lastIdle = i; _lastKernel = k; _lastUser = u; _hasBaseline = true;
                return null;
            }
            ulong di = i - _lastIdle, dk = k - _lastKernel, du = u - _lastUser;
            _lastIdle = i; _lastKernel = k; _lastUser = u;
            ulong total = dk + du;
            return total == 0 || total < di ? null : 100.0 * (total - di) / total;
        }
    }

    private static ProcessUsage? ReadProcess(Process process)
    {
        try
        {
            return new ProcessUsage(process.Id, process.ProcessName, 0, process.WorkingSet64);
        }
        catch
        {
            return null; // Protected/exited processes are expected to be inaccessible.
        }
        finally
        {
            process.Dispose();
        }
    }

    private static ulong ToUInt64(System.Runtime.InteropServices.ComTypes.FILETIME value) =>
        ((ulong)(uint)value.dwHighDateTime << 32) | (uint)value.dwLowDateTime;

    [DllImport("kernel32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool GetSystemTimes(
        out System.Runtime.InteropServices.ComTypes.FILETIME idleTime,
        out System.Runtime.InteropServices.ComTypes.FILETIME kernelTime,
        out System.Runtime.InteropServices.ComTypes.FILETIME userTime);

    [DllImport("kernel32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool GlobalMemoryStatusEx(ref MemoryStatusEx buffer);

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Auto)]
    private struct MemoryStatusEx
    {
        public uint Length, MemoryLoad;
        public ulong TotalPhysical, AvailablePhysical, TotalPageFile, AvailablePageFile,
            TotalVirtual, AvailableVirtual, AvailableExtendedVirtual;
    }
}
