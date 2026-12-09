namespace ABM.SystemExplorer.Telemetry;

/// <summary>
/// Vendor sensor providers are optional capabilities. A provider must report unavailable
/// when its driver/API is absent; it must never fabricate a reading.
/// </summary>
public static class VendorProviderCatalog
{
    public static IReadOnlyList<string> PlannedProviders { get; } =
    [
        "NVIDIA NVML — temperature and clock telemetry",
        "AMD ADLX — GPU metrics and thermal sensors",
        "Intel IGCL — GPU telemetry (64-bit driver/API requirements)"
    ];
}
