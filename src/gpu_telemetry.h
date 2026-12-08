#ifndef ABM_GPU_TELEMETRY_H
#define ABM_GPU_TELEMETRY_H
#include <windows.h>
typedef void (*GpuTelemetryAddRow)(const wchar_t *key, const wchar_t *value);
void gpu_telemetry_sample(void);
void gpu_telemetry_report(GpuTelemetryAddRow add_row);
BOOL gpu_telemetry_memory_pressure(void);
#endif
