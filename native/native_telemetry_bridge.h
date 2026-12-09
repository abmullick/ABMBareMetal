#ifndef ABM_NATIVE_TELEMETRY_BRIDGE_H
#define ABM_NATIVE_TELEMETRY_BRIDGE_H

#include <windows.h>

#ifdef ABM_NATIVE_BRIDGE_EXPORTS
#define ABM_BRIDGE_API __declspec(dllexport)
#else
#define ABM_BRIDGE_API __declspec(dllimport)
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ABM_TELEMETRY_ROW {
    wchar_t key[128];
    wchar_t value[512];
} ABM_TELEMETRY_ROW;

ABM_BRIDGE_API int __cdecl ABM_CollectHardwareInventory(ABM_TELEMETRY_ROW *rows, int capacity);
ABM_BRIDGE_API int __cdecl ABM_CollectSystemInventory(ABM_TELEMETRY_ROW *rows, int capacity);\nABM_BRIDGE_API int __cdecl ABM_CollectGpuTelemetry(ABM_TELEMETRY_ROW *rows, int capacity);
ABM_BRIDGE_API unsigned int __cdecl ABM_NativeTelemetryAbiVersion(void);
ABM_BRIDGE_API int __cdecl ABM_CollectAmdAdlxTelemetry(ABM_TELEMETRY_ROW *rows, int capacity);
ABM_BRIDGE_API int __cdecl ABM_CollectIntelIgclTelemetry(ABM_TELEMETRY_ROW *rows, int capacity);

ABM_BRIDGE_API void __cdecl ABM_SampleAdvisor(void);
ABM_BRIDGE_API int __cdecl ABM_CollectAdvisorReport(ABM_TELEMETRY_ROW *rows, int capacity);
ABM_BRIDGE_API int __cdecl ABM_CollectPowerInfo(ABM_TELEMETRY_ROW *rows, int capacity);
ABM_BRIDGE_API int __cdecl ABM_CollectAdvancedPowerInfo(ABM_TELEMETRY_ROW *rows, int capacity);
ABM_BRIDGE_API unsigned long __cdecl ABM_ApplyPowerProfile(int profile);
ABM_BRIDGE_API unsigned long __cdecl ABM_RestorePowerProfile(void);
ABM_BRIDGE_API unsigned long __cdecl ABM_ApplyAdvancedProfile(int profile);
ABM_BRIDGE_API unsigned long __cdecl ABM_RestoreAdvancedProfile(void);

#ifdef __cplusplus
}
#endif
#endif
