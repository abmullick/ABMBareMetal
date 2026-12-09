#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <powrprof.h>
#include <wchar.h>
#include <stdio.h>
#include "cpu_telemetry.h"
static BOOL g_valid;
static DWORD g_processors;
static double g_avg_current_mhz;
static DWORD g_min_current_mhz,g_max_current_mhz,g_max_rated_mhz;
void cpu_telemetry_sample(void) {
 DWORD count=GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
 if(!count||count>4096){g_valid=FALSE;return;}
 PROCESSOR_POWER_INFORMATION *p=(PROCESSOR_POWER_INFORMATION*)HeapAlloc(GetProcessHeap(),HEAP_ZERO_MEMORY,sizeof(*p)*count);
 if(!p){g_valid=FALSE;return;}
 NTSTATUS s=CallNtPowerInformation(ProcessorInformation,NULL,0,p,(ULONG)(sizeof(*p)*count));
 if(s!=0){HeapFree(GetProcessHeap(),0,p);g_valid=FALSE;return;}
 ULONGLONG total=0; DWORD n=0,mn=0xFFFFFFFF,mx=0,rate=0;
 for(DWORD i=0;i<count;i++){if(!p[i].CurrentMhz)continue;total+=p[i].CurrentMhz;n++;
 if(p[i].CurrentMhz<mn)mn=p[i].CurrentMhz;if(p[i].CurrentMhz>mx)mx=p[i].CurrentMhz;if(p[i].MaxMhz>rate)rate=p[i].MaxMhz;}
 HeapFree(GetProcessHeap(),0,p);if(!n){g_valid=FALSE;return;}
 g_processors=n;g_avg_current_mhz=(double)total/n;g_min_current_mhz=mn;g_max_current_mhz=mx;g_max_rated_mhz=rate;g_valid=TRUE;
}
void cpu_telemetry_report(CpuTelemetryAddRow add) {
 if(!add)return;
 if(!g_valid){add(L"CPU frequency telemetry",L"Unavailable: Windows processor power information is not exposed on this system");}
 else {wchar_t v[256];swprintf_s(v,256,L"Average %.0f MHz; logical-processor range %lu-%lu MHz; reported maximum %lu MHz (%lu processors)",g_avg_current_mhz,g_min_current_mhz,g_max_current_mhz,g_max_rated_mhz,g_processors);add(L"CPU frequency telemetry",v);}
 add(L"CPU frequency interpretation",L"Current frequency is a snapshot, not a throttling diagnosis. Idle states, workload, boost policy, power limits and firmware can all change clock speed.");
 add(L"CPU temperature telemetry",L"Unavailable through a reliable universal Windows CPU-package sensor interface; ACPI thermal-zone readings are not assumed to be CPU-die temperature.");
 add(L"CPU thermal throttling",L"Not assessed: frequency below the reported maximum does not prove thermal throttling. A trustworthy platform-specific throttle-reason sensor is required.");
}
