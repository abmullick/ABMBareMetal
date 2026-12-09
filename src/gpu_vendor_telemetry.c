#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <wchar.h>
#include "gpu_vendor_telemetry.h"

/* Minimal NVML ABI declarations. The vendor library is loaded dynamically;
   no NVIDIA SDK or import library is required to build this application. */
typedef int NvmlReturn;
typedef void *NvmlDevice;
typedef NvmlReturn (__cdecl *NvmlInitFn)(void);
typedef NvmlReturn (__cdecl *NvmlCountFn)(unsigned int *);
typedef NvmlReturn (__cdecl *NvmlHandleFn)(unsigned int, NvmlDevice *);
typedef NvmlReturn (__cdecl *NvmlNameFn)(NvmlDevice, char *, unsigned int);
typedef NvmlReturn (__cdecl *NvmlTemperatureFn)(NvmlDevice, unsigned int, unsigned int *);
typedef NvmlReturn (__cdecl *NvmlClockFn)(NvmlDevice, unsigned int, unsigned int *);
typedef NvmlReturn (__cdecl *NvmlShutdownFn)(void);

static HMODULE g_nvml;
static NvmlInitFn g_init;
static NvmlCountFn g_count;
static NvmlHandleFn g_handle;
static NvmlNameFn g_name;
static NvmlTemperatureFn g_temperature;
static NvmlClockFn g_graphics_clock;
static NvmlClockFn g_memory_clock;
static NvmlShutdownFn g_shutdown;
static BOOL g_initialized;
static BOOL g_available;
static unsigned int g_device_count;
static struct {
    wchar_t name[96];
    BOOL temperature_valid, graphics_valid, memory_valid;
    unsigned int temperature_c, graphics_mhz, memory_mhz;
} g_devices[8];

static void resolve_api(void) {
    if (g_nvml) return;
    g_nvml = LoadLibraryW(L"nvml.dll");
    if (!g_nvml) return;
#define NVML_PROC(field, type, symbol) g_##field = (type)GetProcAddress(g_nvml, symbol)
    NVML_PROC(init, NvmlInitFn, "nvmlInit_v2");
    NVML_PROC(count, NvmlCountFn, "nvmlDeviceGetCount_v2");
    NVML_PROC(handle, NvmlHandleFn, "nvmlDeviceGetHandleByIndex_v2");
    NVML_PROC(name, NvmlNameFn, "nvmlDeviceGetName");
    NVML_PROC(temperature, NvmlTemperatureFn, "nvmlDeviceGetTemperature");
    NVML_PROC(graphics_clock, NvmlClockFn, "nvmlDeviceGetClockInfo");
    NVML_PROC(memory_clock, NvmlClockFn, "nvmlDeviceGetClockInfo");
    NVML_PROC(shutdown, NvmlShutdownFn, "nvmlShutdown");
#undef NVML_PROC
    if (!g_init || !g_count || !g_handle || !g_name || !g_temperature ||
        !g_graphics_clock || !g_memory_clock) {
        FreeLibrary(g_nvml); g_nvml = NULL; return;
    }
}
void gpu_vendor_telemetry_sample(void) {
    g_available = FALSE; g_device_count = 0;
    ZeroMemory(g_devices, sizeof(g_devices));
    resolve_api();
    if (!g_nvml) return;
    if (!g_initialized) {
        if (g_init() != 0) return;
        g_initialized = TRUE;
    }
    unsigned int count = 0;
    if (g_count(&count) != 0) return;
    if (count > 8) count = 8;
    for (unsigned int i = 0; i < count; ++i) {
        NvmlDevice device = NULL;
        if (g_handle(i, &device) != 0 || !device) continue;
        unsigned int slot = g_device_count++;
        char name[96] = "NVIDIA GPU";
        if (g_name(device, name, sizeof(name)) == 0) {
            int n = MultiByteToWideChar(CP_UTF8, 0, name, -1, g_devices[slot].name, 96);
            if (n == 0) MultiByteToWideChar(CP_ACP, 0, name, -1, g_devices[slot].name, 96);
        } else wcscpy_s(g_devices[slot].name, 96, L"NVIDIA GPU");
        /* NVML enum values: GPU temperature sensor=0, graphics clock=0,
           memory clock=2. Only publish values returned successfully. */
        g_devices[slot].temperature_valid = g_temperature(device, 0, &g_devices[slot].temperature_c) == 0;
        g_devices[slot].graphics_valid = g_graphics_clock(device, 0, &g_devices[slot].graphics_mhz) == 0;
        g_devices[slot].memory_valid = g_memory_clock(device, 2, &g_devices[slot].memory_mhz) == 0;
        g_available = g_available || g_devices[slot].temperature_valid ||
                      g_devices[slot].graphics_valid || g_devices[slot].memory_valid;
    }
}
void gpu_vendor_telemetry_report(GpuVendorTelemetryAddRow add) {
    if (!add) return;
    if (!g_nvml) {
        add(L"GPU vendor sensor provider", L"NVML unavailable: NVIDIA management library (nvml.dll) was not found; vendor temperature and clock readings are not assessed");
        return;
    }
    if (!g_initialized || !g_device_count) {
        add(L"GPU vendor sensor provider", L"NVML loaded, but no supported NVIDIA device telemetry was returned");
        return;
    }
    add(L"GPU vendor sensor provider", L"NVIDIA NVML dynamically loaded; device indices are NVML order and are not asserted to match DXGI adapter numbering");
    for (unsigned int i = 0; i < g_device_count; ++i) {
        wchar_t key[96], value[256];
        swprintf_s(key, 96, L"GPU vendor device %u", i + 1);
        add(key, g_devices[i].name);
        swprintf_s(key, 96, L"GPU temperature %u", i + 1);
        if (g_devices[i].temperature_valid)
            swprintf_s(value, 256, L"%u C (NVML GPU sensor; not CPU temperature)", g_devices[i].temperature_c);
        else wcscpy_s(value, 256, L"Not exposed by this device/driver");
        add(key, value);
        swprintf_s(key, 96, L"GPU graphics clock %u", i + 1);
        if (g_devices[i].graphics_valid) swprintf_s(value, 256, L"%u MHz (current snapshot)", g_devices[i].graphics_mhz);
        else wcscpy_s(value, 256, L"Not exposed by this device/driver");
        add(key, value);
        swprintf_s(key, 96, L"GPU memory clock %u", i + 1);
        if (g_devices[i].memory_valid) swprintf_s(value, 256, L"%u MHz (current snapshot)", g_devices[i].memory_mhz);
        else wcscpy_s(value, 256, L"Not exposed by this device/driver");
        add(key, value);
    }
    if (!g_available)
        add(L"GPU vendor telemetry status", L"NVML is present but this driver/device did not return temperature or clock readings");
}
