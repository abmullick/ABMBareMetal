namespace ABM.SystemExplorer.Telemetry;

public sealed record HardwareSnapshot(
    DateTimeOffset CapturedAt,
    double? CpuUtilizationPercent,
    ulong? TotalPhysicalMemoryBytes,
    ulong? AvailablePhysicalMemoryBytes,
    IReadOnlyList<ProcessUsage> TopProcesses,
    IReadOnlyList<SensorReading> Sensors,
    IReadOnlyList<string> Diagnostics,\n    IReadOnlyList<NativeTelemetryRow>? NativeRows = null);

public sealed record ProcessUsage(int ProcessId, string Name, double? CpuPercent, long WorkingSetBytes);
public sealed record SensorReading(string Device, string Sensor, double? Value, string Unit, string Status, string Provider);

public interface IHardwareTelemetryProvider
{
    string Name { get; }
    ValueTask<HardwareSnapshot> CaptureAsync(CancellationToken cancellationToken = default);
}
\npublic sealed record NativeTelemetryRow(string Category, string Value);\n