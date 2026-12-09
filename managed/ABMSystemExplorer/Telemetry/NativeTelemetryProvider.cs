using System.Runtime.InteropServices;

namespace ABM.SystemExplorer.Telemetry;

/// <summary>
/// Combines the managed Windows baseline with the existing native DXGI, PDH,
/// NVML and Windows storage collectors through a versioned C ABI.
/// </summary>
public sealed class NativeTelemetryProvider : IHardwareTelemetryProvider
{
    private const int RowCapacity = 256;
    private readonly WindowsTelemetryProvider _windows = new();
    private bool _inventoryCollected;
    private IReadOnlyList<NativeTelemetryRow> _inventoryRows = Array.Empty<NativeTelemetryRow>();
    private bool _nativeUnavailable;
    private string _nativeStatus = "Native bridge not sampled";

    public string Name => "Windows / Win32 + DXGI, PDH, NVIDIA NVML, AMD ADLX, Intel IGCL and storage";
    public string NativeStatus => _nativeStatus;

    public async ValueTask<HardwareSnapshot> CaptureAsync(CancellationToken cancellationToken = default)
    {
        var snapshot = await _windows.CaptureAsync(cancellationToken);
        var rows = new List<NativeTelemetryRow>();
        var diagnostics = snapshot.Diagnostics.ToList();

        if (!_nativeUnavailable)
        {
            try
            {
                uint abi = NativeMethods.GetAbiVersion();
                if (abi != 1)
                    throw new InvalidOperationException($"Unsupported native telemetry ABI version: {abi}.");

                if (!_inventoryCollected)
                {
                    _inventoryRows = Collect(NativeMethods.CollectHardwareInventory);
                    _inventoryCollected = true;
                }

                rows.AddRange(_inventoryRows);
                rows.AddRange(Collect(NativeMethods.CollectGpuTelemetry));
                _nativeStatus = $"Native bridge active · {rows.Count} rows";
            }
            catch (DllNotFoundException)
            {
                _nativeUnavailable = true;
                _nativeStatus = "Native bridge unavailable · DLL not found";
                diagnostics.Add("ABMSystemTelemetry.dll was not found. Build it with build-native-bridge.bat; managed CPU/memory telemetry remains available.");
            }
            catch (BadImageFormatException)
            {
                _nativeUnavailable = true;
                _nativeStatus = "Native bridge architecture mismatch";
                diagnostics.Add("The native telemetry DLL architecture does not match the managed process (the supported build is x64).");
            }
            catch (Exception ex) when (ex is EntryPointNotFoundException or InvalidOperationException or MarshalDirectiveException)
            {
                _nativeUnavailable = true;
                _nativeStatus = "Native bridge incompatible";
                diagnostics.Add($"Native telemetry bridge could not be used: {ex.Message}");
            }
        }
        else
        {
            diagnostics.Add("Native telemetry bridge is unavailable; only the managed Windows baseline is active.");
        }

        return snapshot with
        {
            Diagnostics = diagnostics,
            NativeRows = rows
        };
    }


    public IReadOnlyList<NativeTelemetryRow> CollectSystemInventory() =>\n        Collect(NativeMethods.CollectSystemInventory);\n\n    public void SampleAdvisor() => NativeMethods.SampleAdvisor();

    public IReadOnlyList<NativeTelemetryRow> CollectAdvisorReport() =>
        Collect(NativeMethods.CollectAdvisorReport);

    public IReadOnlyList<NativeTelemetryRow> CollectPowerInfo() =>
        Collect(NativeMethods.CollectPowerInfo);

    public IReadOnlyList<NativeTelemetryRow> CollectAdvancedPowerInfo() =>
        Collect(NativeMethods.CollectAdvancedPowerInfo);

    public uint ApplyPowerProfile(int profile) => NativeMethods.ApplyPowerProfile(profile);
    public uint RestorePowerProfile() => NativeMethods.RestorePowerProfile();
    public uint ApplyAdvancedProfile(int profile) => NativeMethods.ApplyAdvancedProfile(profile);
    public uint RestoreAdvancedProfile() => NativeMethods.RestoreAdvancedProfile();

    private static IReadOnlyList<NativeTelemetryRow> Collect(Func<NativeRow[], int, int> collector)
    {
        var buffer = new NativeRow[RowCapacity];
        int count = Math.Clamp(collector(buffer, buffer.Length), 0, buffer.Length);
        var rows = new List<NativeTelemetryRow>(count);
        for (int i = 0; i < count; i++)
        {
            string key = buffer[i].Key ?? string.Empty;
            string value = buffer[i].Value ?? "Not available";
            if (!string.IsNullOrWhiteSpace(key))
                rows.Add(new NativeTelemetryRow(key, value));
        }
        return rows;
    }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct NativeRow
    {
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 128)]
        public string Key;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 512)]
        public string Value;
    }

    private static class NativeMethods
    {
        private const string Library = "ABMSystemTelemetry.dll";

        [DllImport(Library, EntryPoint = "ABM_NativeTelemetryAbiVersion", CallingConvention = CallingConvention.Cdecl)]
        internal static extern uint GetAbiVersion();

        [DllImport(Library, EntryPoint = "ABM_CollectHardwareInventory", CallingConvention = CallingConvention.Cdecl)]
        internal static extern int CollectHardwareInventory([Out] NativeRow[] rows, int capacity);

        [DllImport(Library, EntryPoint = "ABM_CollectSystemInventory", CallingConvention = CallingConvention.Cdecl)]\n        internal static extern int CollectSystemInventory([Out] NativeRow[] rows, int capacity);\n\n        [DllImport(Library, EntryPoint = "ABM_CollectGpuTelemetry", CallingConvention = CallingConvention.Cdecl)]
        internal static extern int CollectGpuTelemetry([Out] NativeRow[] rows, int capacity);

        [DllImport(Library, EntryPoint = "ABM_SampleAdvisor", CallingConvention = CallingConvention.Cdecl)]
        internal static extern void SampleAdvisor();

        [DllImport(Library, EntryPoint = "ABM_CollectAdvisorReport", CallingConvention = CallingConvention.Cdecl)]
        internal static extern int CollectAdvisorReport([Out] NativeRow[] rows, int capacity);

        [DllImport(Library, EntryPoint = "ABM_CollectPowerInfo", CallingConvention = CallingConvention.Cdecl)]
        internal static extern int CollectPowerInfo([Out] NativeRow[] rows, int capacity);

        [DllImport(Library, EntryPoint = "ABM_CollectAdvancedPowerInfo", CallingConvention = CallingConvention.Cdecl)]
        internal static extern int CollectAdvancedPowerInfo([Out] NativeRow[] rows, int capacity);

        [DllImport(Library, EntryPoint = "ABM_ApplyPowerProfile", CallingConvention = CallingConvention.Cdecl)]
        internal static extern uint ApplyPowerProfile(int profile);

        [DllImport(Library, EntryPoint = "ABM_RestorePowerProfile", CallingConvention = CallingConvention.Cdecl)]
        internal static extern uint RestorePowerProfile();

        [DllImport(Library, EntryPoint = "ABM_ApplyAdvancedProfile", CallingConvention = CallingConvention.Cdecl)]
        internal static extern uint ApplyAdvancedProfile(int profile);

        [DllImport(Library, EntryPoint = "ABM_RestoreAdvancedProfile", CallingConvention = CallingConvention.Cdecl)]
        internal static extern uint RestoreAdvancedProfile();

    }
}
