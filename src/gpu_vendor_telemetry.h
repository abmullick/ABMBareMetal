#ifndef ABM_GPU_VENDOR_TELEMETRY_H
#define ABM_GPU_VENDOR_TELEMETRY_H
#include <windows.h>
typedef void (*GpuVendorTelemetryAddRow)(const wchar_t *key, const wchar_t *value);
void gpu_vendor_telemetry_sample(void);
void gpu_vendor_telemetry_report(GpuVendorTelemetryAddRow add_row);
#endif
