#include <windows.h>
#include <string>
#include <cwchar>
#include "SDK/ADLXHelper/Windows/Cpp/ADLXHelper.h"
#include "SDK/Include/IPerformanceMonitoring3.h"
#include "native_telemetry_bridge.h"

static void add_metric(ABM_TELEMETRY_ROW* rows, int capacity, int* count,
                       const wchar_t* gpu, const wchar_t* metric, double value,
                       const wchar_t* unit, int precision = 1) {
    if (*count >= capacity) return;
    auto& row = rows[(*count)++];
    swprintf_s(row.key, 128, L"AMD %s · %s", gpu, metric);
    swprintf_s(row.value, 512, precision == 0 ? L"%.0f %s" : L"%.1f %s", value, unit);
}

extern "C" __declspec(dllexport)
int __cdecl ABM_CollectAmdAdlxTelemetry(ABM_TELEMETRY_ROW* rows, int capacity) {
    if (!rows || capacity <= 0) return 0;
    int count = 0;
    ADLXHelper helper;
    if (!ADLX_SUCCEEDED(helper.Initialize())) {
        swprintf_s(rows[count].key, 128, L"AMD ADLX provider");
        swprintf_s(rows[count++].value, 512, L"Not available · AMD ADLX runtime/driver not detected");
        return count;
    }
    {
        auto* system = helper.GetSystemServices();
        adlx::IADLXPerformanceMonitoringServicesPtr services;
        adlx::IADLXGPUListPtr gpus;
        if (!system || !ADLX_SUCCEEDED(system->GetPerformanceMonitoringServices(&services)) ||
            !ADLX_SUCCEEDED(system->GetGPUs(&gpus))) {
            swprintf_s(rows[count].key, 128, L"AMD ADLX provider");
            swprintf_s(rows[count++].value, 512, L"Initialized, but GPU performance interfaces are unavailable");
        } else {
            for (auto index = gpus->Begin(); index != gpus->End() && count < capacity; ++index) {
                adlx::IADLXGPUPtr gpu;
                if (!ADLX_SUCCEEDED(gpus->At(index, &gpu)) || !gpu) continue;
                const char* rawName = nullptr;
                gpu->Name(&rawName);
                wchar_t gpuName[128] = L"AMD GPU";
                if (rawName) MultiByteToWideChar(CP_UTF8, 0, rawName, -1, gpuName, 128);

                adlx::IADLXGPUMetricsSupportPtr support;
                adlx::IADLXGPUMetricsPtr metrics;
                if (!ADLX_SUCCEEDED(services->GetSupportedGPUMetrics(gpu, &support)) ||
                    !ADLX_SUCCEEDED(services->GetCurrentGPUMetrics(gpu, &metrics))) {
                    swprintf_s(rows[count].key, 128, L"AMD %s", gpuName);
                    swprintf_s(rows[count++].value, 512, L"Metrics unavailable from current driver");
                    continue;
                }
                adlx_bool supported = false;
                adlx_double d = 0;
                adlx_int n = 0;
#define AMD_DOUBLE(check, read, label, unit) \
                supported = false; \
                if (ADLX_SUCCEEDED(support->check(&supported)) && supported && ADLX_SUCCEEDED(metrics->read(&d))) \
                    add_metric(rows, capacity, &count, gpuName, label, d, unit);
#define AMD_INT(check, read, label, unit) \
                supported = false; \
                if (ADLX_SUCCEEDED(support->check(&supported)) && supported && ADLX_SUCCEEDED(metrics->read(&n))) \
                    add_metric(rows, capacity, &count, gpuName, label, n, unit, 0);
                AMD_DOUBLE(IsSupportedGPUUsage, GPUUsage, L"GPU utilization", L"%")
                AMD_DOUBLE(IsSupportedGPUTemperature, GPUTemperature, L"GPU temperature", L"°C")
                AMD_DOUBLE(IsSupportedGPUHotspotTemperature, GPUHotspotTemperature, L"GPU hotspot", L"°C")
                AMD_DOUBLE(IsSupportedGPUPower, GPUPower, L"GPU power", L"W")
                AMD_DOUBLE(IsSupportedGPUTotalBoardPower, GPUTotalBoardPower, L"Total board power", L"W")
                AMD_INT(IsSupportedGPUClockSpeed, GPUClockSpeed, L"GPU clock", L"MHz")
                AMD_INT(IsSupportedGPUVRAMClockSpeed, GPUVRAMClockSpeed, L"VRAM clock", L"MHz")
                AMD_INT(IsSupportedGPUFanSpeed, GPUFanSpeed, L"Fan speed", L"RPM")
                AMD_INT(IsSupportedGPUVRAM, GPUVRAM, L"Dedicated VRAM", L"MB")
#undef AMD_DOUBLE
#undef AMD_INT
            }
        }
    }
    helper.Terminate();
    if (count == 0 && capacity > 0) {
        swprintf_s(rows[count].key, 128, L"AMD ADLX provider");
        swprintf_s(rows[count++].value, 512, L"No AMD GPU or supported sensor values reported");
    }
    return count;
}
