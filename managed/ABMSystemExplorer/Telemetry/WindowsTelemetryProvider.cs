using System.Diagnostics;
using System.Runtime.InteropServices;

namespace ABM.SystemExplorer.Telemetry;

/// <summary>Baseline Windows telemetry. Vendor-specific sensors remain separate providers.</summary>
public sealed class WindowsTelemetryProvider : IHardwareTelemetryProvider
{
    private readonly object _sync = new();
    private readonly Dictionary<int, ProcessBaseline> _processBaselines = new();
    private ulong _lastIdle, _lastKernel, _lastUser;
    private bool _hasBaseline;
    private DateTimeOffset? _lastProcessSampleAt;

    public string Name => "Windows (Win32)";

    public ValueTask<HardwareSnapshot> CaptureAsync(CancellationToken cancellationToken = default)
    {
        cancellationToken.ThrowIfCancellationRequested();
        var capturedAt = DateTimeOffset.UtcNow;
        double? cpu = ReadCpu();
        var memory = new MemoryStatusEx { Length = (uint)Marshal.SizeOf<MemoryStatusEx>() };
        bool hasMemory = GlobalMemoryStatusEx(ref memory);

        var samples = Process.GetProcesses()
            .Select(p => ReadProcess(p))
            .Where(p => p is not null)
            .Cast<ProcessSample>()
            .ToArray();
        var processes = AddProcessCpuPercentages(samples, capturedAt)
            .OrderByDescending(p => p.WorkingSetBytes)
            .Take(5)
            .ToArray();

        var diagnostics = new List<string>
        {
            "System CPU utilization is sampled from GetSystemTimes.",
            "Per-process CPU is calculated from process CPU-time deltas over the sampling interval and normalized by logical processor count.",
            "Process CPU values are unavailable on the first sample and for processes that cannot be queried.",
            "Temperature and clock sensors are supplied by optional vendor providers; absence is not interpreted as zero."
        };

        var sensors = new[]
        {
            new SensorReading("CPU", "Package temperature", null, "°C", "Not available from the generic Windows provider", Name)
        };

        var snapshot = new HardwareSnapshot(
            capturedAt.ToLocalTime(),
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

    private IReadOnlyList<ProcessUsage> AddProcessCpuPercentages(
        IReadOnlyList<ProcessSample> samples, DateTimeOffset capturedAt)
    {
        lock (_sync)
        {
            double? elapsed = _lastProcessSampleAt is DateTimeOffset previous
                ? (capturedAt - previous).TotalSeconds
                : null;
            var currentIds = new HashSet<int>();
            var result = new List<ProcessUsage>(samples.Count);

            foreach (var sample in samples)
            {
                currentIds.Add(sample.ProcessId);
                double? percent = null;
                if (elapsed is > 0 && _processBaselines.TryGetValue(sample.ProcessId, out var prior) &&
                    prior.StartTimeUtcTicks == sample.StartTimeUtcTicks)
                {
                    var cpuDelta = (sample.TotalProcessorTime - prior.TotalProcessorTime).TotalSeconds;
                    if (cpuDelta >= 0)
                        percent = Math.Clamp(cpuDelta / elapsed.Value / Environment.ProcessorCount * 100.0, 0, 100);
                }

                _processBaselines[sample.ProcessId] = new ProcessBaseline(
                    sample.StartTimeUtcTicks, sample.TotalProcessorTime);
                result.Add(new ProcessUsage(sample.ProcessId, sample.Name, percent, sample.WorkingSetBytes));
            }

            foreach (var staleId in _processBaselines.Keys.Where(id => !currentIds.Contains(id)).ToArray())
                _processBaselines.Remove(staleId);

            _lastProcessSampleAt = capturedAt;
            return result;
        }
    }

    private static ProcessSample? ReadProcess(Process process)
    {
        try
        {
            return new ProcessSample(
                process.Id,
                process.ProcessName,
                process.WorkingSet64,
                process.TotalProcessorTime,
                process.StartTime.ToUniversalTime().Ticks);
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

    private sealed record ProcessSample(
        int ProcessId, string Name, long WorkingSetBytes,
        TimeSpan TotalProcessorTime, long StartTimeUtcTicks);

    private sealed record ProcessBaseline(long StartTimeUtcTicks, TimeSpan TotalProcessorTime);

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
