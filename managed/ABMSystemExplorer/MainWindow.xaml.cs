using System.Windows;
using Microsoft.Win32;
using System.Text;
using System.IO;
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

        // Size the initial window to the usable desktop area, including taskbar/DPI work area.
        // Keep the full interface reachable on smaller laptop displays.
        var workArea = SystemParameters.WorkArea;
        MinWidth = 760;
        MinHeight = 540;
        Width = Math.Min(1480, Math.Max(MinWidth, workArea.Width - 32));
        Height = Math.Min(900, Math.Max(MinHeight, workArea.Height - 32));

        _timer.Tick += async (_, _) => await RefreshAsync();
        _advisorTimer.Tick += async (_, _) =>
        {
            if (_provider.NativeStatus.StartsWith("Native bridge active", StringComparison.Ordinal))
            {
                _advisorTimer.Stop();
                try { await Task.Run(() => _provider.SampleAdvisor()); }
                catch { /* surfaced in the next diagnostic report */ }
                finally { _advisorTimer.Start(); }
            }
        };
        Loaded += async (_, _) =>
        {
            await RefreshAsync();
            await RefreshPowerInfoAsync();
            _advisorTimer.Start();
            _timer.Start();
        };
        Closed += (_, _) => { _timer.Stop(); _advisorTimer.Stop(); };
    }

    private async void RefreshButton_Click(object sender, RoutedEventArgs e) => await RefreshAsync();


    private void ExportDiagnostics_Click(object sender, RoutedEventArgs e)
    {
        try
        {
            var dialog = new SaveFileDialog
            {
                Title = "Save ABM System Explorer hardware diagnostics",
                FileName = $"ABM-System-Diagnostics-{DateTime.Now:yyyyMMdd-HHmmss}.txt",
                Filter = "Text report (*.txt)|*.txt",
                DefaultExt = ".txt"
            };
            if (dialog.ShowDialog(this) != true) return;

            var report = new StringBuilder();
            report.AppendLine("ABM SYSTEM EXPLORER - HARDWARE DIAGNOSTICS");
            report.AppendLine($"Generated: {DateTimeOffset.Now:O}");
            report.AppendLine($"OS: {RuntimeInformation.OSDescription}");
            report.AppendLine($"Architecture: {RuntimeInformation.OSArchitecture} / process {RuntimeInformation.ProcessArchitecture}");
            report.AppendLine($"Logical processors: {Environment.ProcessorCount}");
            report.AppendLine($"Telemetry provider: {_provider.Name}");
            report.AppendLine($"Native bridge status: {_provider.NativeStatus}");
            report.AppendLine();

            if (_lastSnapshot is not null)
            {
                report.AppendLine("MANAGED CPU / MEMORY / PROCESS SNAPSHOT");
                report.AppendLine($"Captured: {_lastSnapshot.CapturedAt:O}");
                report.AppendLine($"CPU utilization: {_lastSnapshot.CpuUtilizationPercent?.ToString("F1") ?? "Unavailable"}%");
                report.AppendLine($"Total physical memory: {_lastSnapshot.TotalPhysicalMemoryBytes?.ToString() ?? "Unavailable"} bytes");
                report.AppendLine($"Available physical memory: {_lastSnapshot.AvailablePhysicalMemoryBytes?.ToString() ?? "Unavailable"} bytes");
                foreach (var process in _lastSnapshot.TopProcesses)
                    report.AppendLine($"Process: {process.Name} PID={process.ProcessId} CPU={process.CpuPercent?.ToString("F1") ?? "Sampling"}% WorkingSet={process.WorkingSetBytes}");
                report.AppendLine();
                report.AppendLine("NATIVE HARDWARE / GPU SENSOR ROWS");
                foreach (var row in _lastSnapshot.NativeRows ?? Array.Empty<NativeTelemetryRow>())
                    report.AppendLine($"{row.Category}: {row.Value}");
                report.AppendLine();
                report.AppendLine("COLLECTION DIAGNOSTICS");
                foreach (var item in _lastSnapshot.Diagnostics) report.AppendLine($"- {item}");
            }

            report.AppendLine();
            report.AppendLine("SYSTEM INVENTORY");
            foreach (var row in _provider.CollectSystemInventory())
                report.AppendLine($"{row.Category}: {row.Value}");
            report.AppendLine();
            report.AppendLine("OPTIMIZATION ADVISOR");
            foreach (var row in _provider.CollectAdvisorReport())
                report.AppendLine($"{row.Category}: {row.Value}");
            report.AppendLine();
            report.AppendLine("WINDOWS POWER PLAN");
            foreach (var row in _provider.CollectPowerInfo())
                report.AppendLine($"{row.Category}: {row.Value}");
            report.AppendLine();
            report.AppendLine("ADVANCED CPU POWER POLICY");
            foreach (var row in _provider.CollectAdvancedPowerInfo())
                report.AppendLine($"{row.Category}: {row.Value}");

            File.WriteAllText(dialog.FileName, report.ToString(), Encoding.UTF8);
            MessageBox.Show("Diagnostics exported. Please review the report for device identifiers before sharing it.",
                "ABM System Explorer", MessageBoxButton.OK, MessageBoxImage.Information);
        }
        catch (Exception ex)
        {
            MessageBox.Show($"Could not export diagnostics: {ex.Message}",
                "ABM System Explorer", MessageBoxButton.OK, MessageBoxImage.Error);
        }
    }

    private void RefreshSystemView_Click(object sender, RoutedEventArgs e) => RefreshSystemInventory();

    private void RefreshSystemInventory()
    {
        try
        {
            SystemViewStatus.Text = "Querying Windows hardware and operating-system inventory…";
            SystemInventoryGrid.ItemsSource = Prioritize(_provider.CollectSystemInventory(), advisor: false);
            SystemViewStatus.Text = $"Read-only WMI inventory · {SystemInventoryGrid.Items.Count} properties · " +
                                    $"Captured {DateTime.Now:T}. Some fields are hidden by firmware or Windows on certain devices.";
        }
        catch (Exception ex)
        {
            SystemViewStatus.Text = $"System inventory unavailable: {ex.Message}";
        }
    }

    private void AdvisorRefresh_Click(object sender, RoutedEventArgs e)
    {
        try
        {
            _provider.SampleAdvisor();
            var rows = _provider.CollectAdvisorReport();
            AdvisorGrid.ItemsSource = Prioritize(rows, advisor: true);
            UpdateRecommendation(rows);
        }
        catch (Exception ex) { StatusText.Text = $"Advisor unavailable: {ex.Message}"; }
    }

    private async Task RefreshPowerInfoAsync()
    {
        try
        {
            StatusText.Text = "Loading Windows power policy…";
            var result = await Task.Run(() =>
            {
                var power = _provider.CollectPowerInfo();
                var advanced = _provider.CollectAdvancedPowerInfo();
                return (power, advanced);
            });
            PowerInfoGrid.ItemsSource = result.power;
            AdvancedInfoGrid.ItemsSource = result.advanced;
        }
        catch (Exception ex) { StatusText.Text = "Power policy query unavailable: " + ex.Message; }
    }

    private async void ApplyConfirmed(string title, string description, Func<uint> action)
    {
        var answer = MessageBox.Show(
            $"{description}\n\nABM will capture the current Windows policy, apply the change, then read it again to verify what actually changed. Original settings are retained for restoration during this session. Continue?",
            title, MessageBoxButton.YesNo, MessageBoxImage.Warning);
        if (answer != MessageBoxResult.Yes) return;

        try
        {
            StatusText.Text = $"Verifying baseline before {title}…";
            var before = await Task.Run(() => ReadPowerPolicySnapshot());
            uint result = await Task.Run(action);
            if (result != 0)
            {
                MessageBox.Show($"{title} failed. Windows error code: {result}. No success is reported.",
                    "ABM System Explorer", MessageBoxButton.OK, MessageBoxImage.Warning);
                return;
            }

            await Task.Delay(350);
            var after = await Task.Run(() => ReadPowerPolicySnapshot());
            var changes = ComparePowerPolicy(before, after);
            PowerInfoGrid.ItemsSource = after.power;
            AdvancedInfoGrid.ItemsSource = after.advanced;

            string verification = changes.Count == 0
                ? "Windows returned success, but the read-back values did not show a detectable difference. The setting may already have had the requested value, or the change may not be exposed by this provider."
                : "Verified read-back changes:\n" + string.Join("\n", changes.Take(12));
            StatusText.Text = changes.Count == 0
                ? $"{title}: command succeeded; no read-back difference detected."
                : $"{title}: verified {changes.Count} policy value change(s).";
            MessageBox.Show($"{title} command succeeded.\n\n{verification}\n\nReview the refreshed policy tables. Restore controls remain available.",
                "ABM System Explorer", MessageBoxButton.OK,
                changes.Count == 0 ? MessageBoxImage.Warning : MessageBoxImage.Information);
        }
        catch (Exception ex)
        {
            MessageBox.Show($"The power change or its verification failed: {ex.Message}",
                "ABM System Explorer", MessageBoxButton.OK, MessageBoxImage.Error);
        }
        finally
        {
            _ = RefreshPowerInfoAsync();
        }
    }

    private (IReadOnlyList<NativeTelemetryRow> power, IReadOnlyList<NativeTelemetryRow> advanced)
        ReadPowerPolicySnapshot() =>
        (_provider.CollectPowerInfo(), _provider.CollectAdvancedPowerInfo());

    private static List<string> ComparePowerPolicy(
        (IReadOnlyList<NativeTelemetryRow> power, IReadOnlyList<NativeTelemetryRow> advanced) before,
        (IReadOnlyList<NativeTelemetryRow> power, IReadOnlyList<NativeTelemetryRow> advanced) after)
    {
        var oldValues = before.power.Concat(before.advanced)
            .GroupBy(row => row.Category, StringComparer.OrdinalIgnoreCase)
            .ToDictionary(group => group.Key, group => group.Last().Value, StringComparer.OrdinalIgnoreCase);
        var newValues = after.power.Concat(after.advanced)
            .GroupBy(row => row.Category, StringComparer.OrdinalIgnoreCase)
            .ToDictionary(group => group.Key, group => group.Last().Value, StringComparer.OrdinalIgnoreCase);

        var changes = new List<string>();
        foreach (var item in newValues.OrderBy(pair => pair.Key, StringComparer.OrdinalIgnoreCase))
        {
            if (!oldValues.TryGetValue(item.Key, out var previous)) continue;
            if (!string.Equals(previous, item.Value, StringComparison.Ordinal))
                changes.Add($"{item.Key}: {previous} → {item.Value}");
        }
        return changes;
    }

    // Advisor action shortcuts reuse the same confirmation and restore safeguards as Power Tuning.
    private void AdvisorResponsive_Click(object sender, RoutedEventArgs e) => Responsive_Click(sender, e);
    private void AdvisorBalanced_Click(object sender, RoutedEventArgs e) => AdvancedBalanced_Click(sender, e);
    private void AdvisorSustained_Click(object sender, RoutedEventArgs e) => Sustained_Click(sender, e);
    private void AdvisorRestoreCpu_Click(object sender, RoutedEventArgs e) => RestoreAdvanced_Click(sender, e);
    private void AdvisorRestorePower_Click(object sender, RoutedEventArgs e) => RestorePower_Click(sender, e);

    private void Balanced_Click(object sender, RoutedEventArgs e) =>
        ApplyConfirmed("Balanced power plan", "Switch the active Windows power plan to Balanced.", () => _provider.ApplyPowerProfile(0));
    private void HighPerformance_Click(object sender, RoutedEventArgs e) =>
        ApplyConfirmed("High performance plan", "Switch the active Windows power plan to High performance. This may increase heat, fan noise and power consumption.", () => _provider.ApplyPowerProfile(1));
    private void PowerSaver_Click(object sender, RoutedEventArgs e) =>
        ApplyConfirmed("Power saver plan", "Switch the active Windows power plan to Power saver.", () => _provider.ApplyPowerProfile(2));
    private void RestorePower_Click(object sender, RoutedEventArgs e) =>
        ApplyConfirmed("Restore previous power plan", "Restore the power plan that was active before the first change in this app session.", _provider.RestorePowerProfile);

    private void Responsive_Click(object sender, RoutedEventArgs e) =>
        ApplyConfirmed("CPU Responsive profile", "Set AC processor energy preference to performance, enable aggressive boost and unpark cores.", () => _provider.ApplyAdvancedProfile(1));
    private void AdvancedBalanced_Click(object sender, RoutedEventArgs e) =>
        ApplyConfirmed("CPU Balanced profile", "Apply the balanced AC processor energy preference, boost and core-parking settings.", () => _provider.ApplyAdvancedProfile(2));
    private void Sustained_Click(object sender, RoutedEventArgs e) =>
        ApplyConfirmed("Max Sustained CPU profile", "Prefer sustained AC CPU performance and unpark cores. This may increase heat and fan noise.", () => _provider.ApplyAdvancedProfile(3));
    private void RestoreAdvanced_Click(object sender, RoutedEventArgs e) =>
        ApplyConfirmed("Restore CPU policy", "Restore the original advanced AC CPU policy captured before the first advanced change in this app session.", _provider.RestoreAdvancedProfile);


    private enum RecommendedAction { None, BalancedCpu, ResponsiveCpu }
    private RecommendedAction _recommendedAction;

    private void UpdateRecommendation(IReadOnlyList<NativeTelemetryRow> rows)
    {
        string evidence = string.Join(" ", rows.Select(r => r.Category + " " + r.Value)).ToLowerInvariant();
        _recommendedAction = RecommendedAction.None;
        if (new[] { "overheating", "thermal limit", "thermal throttling", "temperature critical", "cpu throttling" }.Any(evidence.Contains))
        {
            _recommendedAction = RecommendedAction.BalancedCpu;
            RecommendationTitle.Text = "Reduce aggressive CPU power behaviour";
            RecommendationReason.Text = "The advisor reports a thermal or throttling concern. A balanced CPU policy is the conservative supported response; it may reduce peak boost behaviour.";
            RecommendationImpact.Text = "Expected trade-off: potentially lower heat and fan activity, with some loss of peak performance. Confirm before applying.";
        }
        else if (new[] { "performance limited", "low performance preference", "boost disabled", "processor boost is disabled", "cpu responsiveness" }.Any(evidence.Contains))
        {
            _recommendedAction = RecommendedAction.ResponsiveCpu;
            RecommendationTitle.Text = "Prioritise CPU responsiveness";
            RecommendationReason.Text = "The advisor indicates a processor performance-policy constraint. The responsive profile raises AC performance preference and enables aggressive boost.";
            RecommendationImpact.Text = "Expected trade-off: faster response under load, with potentially higher power use, heat and fan noise.";
        }
        else
        {
            RecommendationTitle.Text = "No change recommended";
            RecommendationReason.Text = "The current advisor findings do not establish a clear, safe power-policy action. Review the evidence below; ABM will not guess or change settings without a supported reason.";
            RecommendationImpact.Text = "No settings will be changed.";
        }
        ApplyRecommendationButton.IsEnabled = _recommendedAction != RecommendedAction.None;
        ApplyRecommendationButton.Content = _recommendedAction == RecommendedAction.BalancedCpu
            ? "Apply balanced CPU policy" : _recommendedAction == RecommendedAction.ResponsiveCpu
                ? "Apply responsive CPU policy" : "No action available";
    }

    private void ApplyRecommendation_Click(object sender, RoutedEventArgs e)
    {
        switch (_recommendedAction)
        {
            case RecommendedAction.BalancedCpu:
                AdvancedBalanced_Click(sender, e);
                break;
            case RecommendedAction.ResponsiveCpu:
                Responsive_Click(sender, e);
                break;
        }
    }

    // Put actionable signals before reference data. The source measurements are never altered.
    private static IReadOnlyList<PrioritizedRow> Prioritize(
        IReadOnlyList<NativeTelemetryRow> rows, bool advisor)
    {
        static int Score(string text, bool isAdvisor)
        {
            string value = text.ToLowerInvariant();
            int score = 0;
            if (isAdvisor)
            {
                if (new[] { "critical", "overheating", "thermal limit", "throttl", "error", "failed" }.Any(value.Contains)) score += 100;
                if (new[] { "warning", "high usage", "high temperature", "low memory", "bottleneck", "attention" }.Any(value.Contains)) score += 70;
                if (new[] { "recommend", "action", "risk", "performance" }.Any(value.Contains)) score += 35;
            }
            if (new[] { "cpu", "processor", "gpu", "memory", "temperature", "thermal", "throttl" }.Any(value.Contains)) score += 30;
            if (new[] { "system", "model", "motherboard", "bios", "operating system", "windows" }.Any(value.Contains)) score += 20;
            if (new[] { "storage", "disk", "drive", "network" }.Any(value.Contains)) score += 10;
            return score;
        }

        return rows.Select(row =>
            {
                int score = Score(row.Category + " " + row.Value, advisor);
                string priority = score >= 100 ? "Critical" : score >= 70 ? "Attention" : score >= 30 ? "Key" : "Detail";
                return new PrioritizedRow(priority, row.Category, row.Value, score);
            })
            .OrderByDescending(row => row.Score)
            .ThenBy(row => row.Category, StringComparer.OrdinalIgnoreCase)
            .ToArray();
    }

    private sealed record PrioritizedRow(string Priority, string Category, string Value, int Score);

    private async Task RefreshAsync()
    {
        try
        {
            RefreshButton.IsEnabled = false;
            // CaptureAsync wraps synchronous Win32 and native DLL work. Keep it off the WPF dispatcher.
            var snapshot = await Task.Run(async () => await _provider.CaptureAsync());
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
            {
                var advisorRows = await Task.Run(() => _provider.CollectAdvisorReport());
                AdvisorGrid.ItemsSource = Prioritize(advisorRows, advisor: true);
                UpdateRecommendation(advisorRows);
            }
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
