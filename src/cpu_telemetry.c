#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <powrprof.h>
#include <wbemidl.h>
#include <oleauto.h>
#include <wchar.h>
#include <stdio.h>
#include "cpu_telemetry.h"

/* PROCESSOR_POWER_INFORMATION is documented by the Power API but is not
   declared by every Windows SDK header version. Keep the documented ABI. */
typedef struct _ABM_PROCESSOR_POWER_INFORMATION {
    ULONG Number;
    ULONG MaxMhz;
    ULONG CurrentMhz;
    ULONG MhzLimit;
    ULONG MaxIdleState;
    ULONG CurrentIdleState;
} ABM_PROCESSOR_POWER_INFORMATION;

static BOOL g_valid;
static DWORD g_processors;
static double g_avg_current_mhz;
static DWORD g_min_current_mhz,g_max_current_mhz,g_max_rated_mhz;
static ULONGLONG g_last_thermal_query;
static BOOL g_thermal_query_done;
static unsigned int g_zone_count;
static double g_zone_celsius[8];
static wchar_t g_zone_name[8][128];

static void sample_acpi_thermal_zones(void) {
    ULONGLONG now=GetTickCount64();
    if(g_thermal_query_done && now-g_last_thermal_query<5000) return;
    g_thermal_query_done=TRUE; g_last_thermal_query=now; g_zone_count=0;
    HRESULT init=CoInitializeEx(NULL,COINIT_APARTMENTTHREADED);
    BOOL uninit=SUCCEEDED(init);
    if(FAILED(init) && init!=RPC_E_CHANGED_MODE) return;
    IWbemLocator *locator=NULL; IWbemServices *services=NULL;
    HRESULT hr=CoCreateInstance(&CLSID_WbemLocator,NULL,CLSCTX_INPROC_SERVER,
                                &IID_IWbemLocator,(void**)&locator);
    if(FAILED(hr)||!locator) goto done;
    BSTR ns=SysAllocString(L"ROOT\\WMI");
    hr=ns?IWbemLocator_ConnectServer(locator,ns,NULL,NULL,NULL,0,NULL,NULL,&services):E_OUTOFMEMORY;
    if(ns) SysFreeString(ns);
    IWbemLocator_Release(locator); locator=NULL;
    if(FAILED(hr)||!services) goto done;
    hr=CoSetProxyBlanket((IUnknown*)services,RPC_C_AUTHN_WINNT,RPC_C_AUTHZ_NONE,
                         NULL,RPC_C_AUTHN_LEVEL_CALL,RPC_C_IMP_LEVEL_IMPERSONATE,NULL,EOAC_NONE);
    if(FAILED(hr)){IWbemServices_Release(services);services=NULL;goto done;}
    IEnumWbemClassObject *enumerator=NULL;
    BSTR lang=SysAllocString(L"WQL");
    BSTR query=SysAllocString(L"SELECT InstanceName, CurrentTemperature FROM MSAcpi_ThermalZoneTemperature");
    hr=(lang&&query)?IWbemServices_ExecQuery(services,lang,query,
        WBEM_FLAG_FORWARD_ONLY|WBEM_FLAG_RETURN_IMMEDIATELY,NULL,&enumerator):E_OUTOFMEMORY;
    if(lang)SysFreeString(lang); if(query)SysFreeString(query);
    if(SUCCEEDED(hr)&&enumerator) {
        for(;;) {
            IWbemClassObject *obj=NULL; ULONG returned=0;
            hr=IEnumWbemClassObject_Next(enumerator,1000,1,&obj,&returned);
            if(FAILED(hr)||!returned||!obj)break;
            VARIANT temp,name; VariantInit(&temp); VariantInit(&name);
            HRESULT ht=IWbemClassObject_Get(obj,L"CurrentTemperature",0,&temp,NULL,NULL);
            HRESULT hn=IWbemClassObject_Get(obj,L"InstanceName",0,&name,NULL,NULL);
            if(SUCCEEDED(ht)&&temp.vt!=VT_NULL&&temp.vt!=VT_EMPTY&&
               g_zone_count<8) {
                VARIANT converted; VariantInit(&converted);
                if(SUCCEEDED(VariantChangeType(&converted,&temp,0,VT_R8))) {
                    double celsius=converted.dblVal/10.0-273.15;
                    unsigned int n=g_zone_count++;
                    g_zone_celsius[n]=celsius;
                    if(SUCCEEDED(hn)&&name.vt==VT_BSTR&&name.bstrVal)
                        wcsncpy_s(g_zone_name[n],128,name.bstrVal,_TRUNCATE);
                    else swprintf_s(g_zone_name[n],128,L"ACPI zone %u",n+1);
                }
                VariantClear(&converted);
            }
            VariantClear(&temp); VariantClear(&name); IWbemClassObject_Release(obj);
        }
        IEnumWbemClassObject_Release(enumerator);
    }
    IWbemServices_Release(services);
done:
    if(locator)IWbemLocator_Release(locator);
    if(uninit)CoUninitialize();
}

void cpu_telemetry_sample(void) {
    DWORD count=GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    if(!count||count>4096){g_valid=FALSE;sample_acpi_thermal_zones();return;}
    ABM_PROCESSOR_POWER_INFORMATION *p=(ABM_PROCESSOR_POWER_INFORMATION*)HeapAlloc(
        GetProcessHeap(),HEAP_ZERO_MEMORY,sizeof(*p)*count);
    if(!p){g_valid=FALSE;sample_acpi_thermal_zones();return;}
    LONG status=(LONG)CallNtPowerInformation(ProcessorInformation,NULL,0,p,
        (ULONG)(sizeof(*p)*count));
    if(status!=0){HeapFree(GetProcessHeap(),0,p);g_valid=FALSE;sample_acpi_thermal_zones();return;}
    ULONGLONG total=0; DWORD n=0,mn=0xFFFFFFFF,mx=0,rate=0;
    for(DWORD i=0;i<count;i++){if(!p[i].CurrentMhz)continue;total+=p[i].CurrentMhz;n++;
        if(p[i].CurrentMhz<mn)mn=p[i].CurrentMhz;
        if(p[i].CurrentMhz>mx)mx=p[i].CurrentMhz;
        if(p[i].MaxMhz>rate)rate=p[i].MaxMhz;
    }
    HeapFree(GetProcessHeap(),0,p);
    if(!n)g_valid=FALSE;
    else {g_processors=n;g_avg_current_mhz=(double)total/n;g_min_current_mhz=mn;
        g_max_current_mhz=mx;g_max_rated_mhz=rate;g_valid=TRUE;}
    sample_acpi_thermal_zones();
}
void cpu_telemetry_report(CpuTelemetryAddRow add) {
    if(!add)return;
    if(!g_valid)add(L"CPU frequency telemetry",L"Unavailable: Windows processor power information is not exposed on this system");
    else {wchar_t v[256];swprintf_s(v,256,L"Average %.0f MHz; logical-processor range %lu-%lu MHz; reported maximum %lu MHz (%lu processors)",g_avg_current_mhz,g_min_current_mhz,g_max_current_mhz,g_max_rated_mhz,g_processors);add(L"CPU frequency telemetry",v);}
    add(L"CPU frequency interpretation",L"Current frequency is a snapshot, not a throttling diagnosis. Idle states, workload, boost policy, power limits and firmware can all change clock speed.");
    if(!g_zone_count)add(L"ACPI thermal-zone telemetry",L"Unavailable: firmware/WMI exposes no readable MSAcpi_ThermalZoneTemperature instances.");
    else for(unsigned int i=0;i<g_zone_count;i++){wchar_t key[160],value[128];swprintf_s(key,160,L"ACPI thermal zone %u",i+1);swprintf_s(value,128,L"%.1f C - %s (not CPU package temperature)",g_zone_celsius[i],g_zone_name[i]);add(key,value);}
    add(L"CPU package temperature",L"Not established by ACPI zone readings; no universal reliable CPU-die sensor is assumed.");
    add(L"CPU thermal throttling",L"Not assessed: frequency below the reported maximum does not prove thermal throttling. A trustworthy platform-specific throttle-reason sensor is required.");
}
