using System.Windows;
using Microsoft.Win32;
using System.Text;
using System.Runtime.InteropServices;
using System.Windows.Threading;
using ABM.SystemExplorer.Telemetry;

namespace ABM.SystemExplorer;

public partial class MainWindow : Window
{
    private readonly NativeTelemetryProvider _provider = new();
    private HardwareSnapshot? _lastSnapshot;
    private readonly DispatcherTimer _timer = new() { Interval = TimeSpan.FromSeconds(5) };
    private readonly DispatcherTimer _advisorTimer = new() { Interval = TimeSpan.FromSeconds(1) };

    public MainWindow()
    {
        InitializeComponent();
        _timer.Tick += async (_, _) => await RefreshAsync();
        _advisorTimer.Tick += (_, _) =>
        {
            if (_provider.NativeStatus.StartsWith("Native bridge active", StringComparison.Ordinal))
            {
                try { _provider.SampleAdvisor(); } catch { /* surfaced in the next diagnostic report */ }
            }
        };
        Loaded += async (_, _) =>
        {
            await RefreshAsync();
            RefreshPowerInfo();
            _advisorTimer.Start();
            _timer.Start();
        };
        Closed += (_, _) => { _timer.Stop(); _advisorTimer.Stop(); };
    }

    private async void RefreshButton_Click(object sender, RoutedEventArgs e) => await RefreshAsync();

    private async Task RefreshAsync()
    {
        try
        {
            RefreshButton.IsEnabled = false;
            var snapshot = await _provider.CaptureAsync();
            _lastSnapshot = snapshot;
            CpuValue.Text = snapshot.CpuUtilizationPercent is double cpu
                ? $"{cpu:F1}%" : "Sampling…";
            MemoryValue.Text = snapshot.AvailablePhysicalMemoryBytes is ulong available
                ? $"{available / 1024d / 1024 / 1024:F1} GB" : "Unavailable";
            ProcessesGrid.ItemsSource = snapshot.TopProcesses.Select(p => new
            {
                p.Name, p.ProcessId,
                CpuDisplay = p.CpuPercent is double processCpu ? $"{processCpu:F1}%" : "Sampling…",
                WorkingSetDisplay = $"{p.WorkingSetBytes / 1024d / 1024:F0} MB"
            }).ToArray();
            ProviderValue.Text = _provider.NativeStatus;
            NativeTelemetryGrid.ItemsSource = snapshot.NativeRows ?? Array.Empty<NativeTelemetryRow>();
            if (_provider.NativeStatus.StartsWith("Native bridge active", StringComparison.Ordinal))
                AdvisorGrid.ItemsSource = _provider.CollectAdvisorReport();
            StatusText.Text = $"Updated {snapshot.CapturedAt.ToLocalTime():T} · {_provider.Name} · " +
                              $"{snapshot.Diagnostics.Count} diagnostic notes";
        }
        catch (Exception ex)
        {
            StatusText.Text = $"Telemetry error: {ex.Message}";
        }
        finally
        {
            RefreshButton.IsEnabled = true;
        }
    }
}
