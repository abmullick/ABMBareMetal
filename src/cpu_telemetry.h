#ifndef ABM_CPU_TELEMETRY_H
#define ABM_CPU_TELEMETRY_H
#include <windows.h>
typedef void (*CpuTelemetryAddRow)(const wchar_t *key, const wchar_t *value);
void cpu_telemetry_sample(void);
void cpu_telemetry_report(CpuTelemetryAddRow add_row);
#endif
