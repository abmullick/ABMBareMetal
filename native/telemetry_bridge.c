#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wchar.h>
#include <string.h>
#include "native_telemetry_bridge.h"
#include "../src/gpu_info.h"
#include "../src/storage_info.h"
#include "../src/gpu_telemetry.h"
#include "../src/gpu_vendor_telemetry.h"
#include "../src/performance_advisor.h"
#include "../src/performance_tuning.h"
#include "../src/advanced_tuning.h"
#include "../src/wmi_inventory.h"

#define ABM_ROW_LIMIT 256
static ABM_TELEMETRY_ROW *g_rows;
static int g_capacity;
static int g_count;

static void append_row(const wchar_t *key, const wchar_t *value) {
    if (!g_rows || g_count >= g_capacity) return;
    ABM_TELEMETRY_ROW *row = &g_rows[g_count++];
    wcsncpy_s(row->key, 128, key ? key : L"", _TRUNCATE);
    wcsncpy_s(row->value, 512, value ? value : L"Not available", _TRUNCATE);
}

static int begin_collection(ABM_TELEMETRY_ROW *rows, int capacity) {
    if (!rows || capacity <= 0) return 0;
    g_rows = rows;
    g_capacity = capacity < ABM_ROW_LIMIT ? capacity : ABM_ROW_LIMIT;
    g_count = 0;
    ZeroMemory(rows, sizeof(ABM_TELEMETRY_ROW) * g_capacity);
    return 1;
}

int __cdecl ABM_CollectHardwareInventory(ABM_TELEMETRY_ROW *rows, int capacity) {
    if (!begin_collection(rows, capacity)) return 0;
    collect_gpu_info(append_row);
    collect_storage_info(append_row);
    g_rows = NULL;
    g_capacity = 0;
    return g_count;
}

int __cdecl ABM_CollectSystemInventory(ABM_TELEMETRY_ROW *rows, int capacity) {
    if (!begin_collection(rows, capacity)) return 0;
    collect_wmi_inventory(append_row);
    g_rows = NULL;
    g_capacity = 0;
    return g_count;
}

int __cdecl ABM_CollectGpuTelemetry(ABM_TELEMETRY_ROW *rows, int capacity) {
    if (!begin_collection(rows, capacity)) return 0;
    gpu_telemetry_sample();
    gpu_vendor_telemetry_sample();
    gpu_telemetry_report(append_row);
    gpu_vendor_telemetry_report(append_row);
    int amd_count = ABM_CollectAmdAdlxTelemetry(rows + g_count, g_capacity - g_count);
    if (amd_count > 0) g_count += amd_count;
    int intel_count = ABM_CollectIntelIgclTelemetry(rows + g_count, g_capacity - g_count);
    if (intel_count > 0) g_count += intel_count;
    g_rows = NULL;
    g_capacity = 0;
    return g_count;
}

unsigned int __cdecl ABM_NativeTelemetryAbiVersion(void) {
    return 1;
}

void __cdecl ABM_SampleAdvisor(void) { advisor_sample(); }

int __cdecl ABM_CollectAdvisorReport(ABM_TELEMETRY_ROW *rows, int capacity) {
    if (!begin_collection(rows, capacity)) return 0;
    collect_advisor_report(append_row);
    g_rows = NULL; g_capacity = 0;
    return g_count;
}

int __cdecl ABM_CollectPowerInfo(ABM_TELEMETRY_ROW *rows, int capacity) {
    if (!begin_collection(rows, capacity)) return 0;
    collect_power_info(append_row);
    g_rows = NULL; g_capacity = 0;
    return g_count;
}

int __cdecl ABM_CollectAdvancedPowerInfo(ABM_TELEMETRY_ROW *rows, int capacity) {
    if (!begin_collection(rows, capacity)) return 0;
    collect_advanced_info(append_row);
    g_rows = NULL; g_capacity = 0;
    return g_count;
}

unsigned long __cdecl ABM_ApplyPowerProfile(int profile) { return apply_power_profile(profile); }
unsigned long __cdecl ABM_RestorePowerProfile(void) { return restore_power_profile(); }
unsigned long __cdecl ABM_ApplyAdvancedProfile(int profile) { return apply_advanced_profile(profile); }
unsigned long __cdecl ABM_RestoreAdvancedProfile(void) { return restore_advanced_profile(); }
