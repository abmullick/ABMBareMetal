#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dxgi1_4.h>
#include <pdh.h>
#include <wchar.h>
#include <stdio.h>
#ifndef PDH_MORE_DATA
#define PDH_MORE_DATA ((PDH_STATUS)0x800007D2L)
#endif
#ifndef PDH_CSTATUS_VALID_DATA
#define PDH_CSTATUS_VALID_DATA ((DWORD)0x00000000L)
#endif
#ifndef PDH_CSTATUS_NEW_DATA
#define PDH_CSTATUS_NEW_DATA ((DWORD)0x00000001L)
#endif
#include "gpu_telemetry.h"

static PDH_HQUERY g_query;
static PDH_HCOUNTER g_engine_counter;
static BOOL g_query_ready;
static BOOL g_engine_valid;
static double g_engine_sum, g_engine_max;
static wchar_t g_engine_name[160];

#define GPU_PROCESS_LIMIT 5
typedef struct { DWORD pid; double activity; wchar_t name[MAX_PATH]; } GpuProcessUsage;
static GpuProcessUsage g_gpu_processes[GPU_PROCESS_LIMIT];
static unsigned int g_gpu_process_count;
static BOOL g_gpu_process_valid;
static DWORD parse_gpu_pid(const wchar_t *instance) {
    const wchar_t *p = wcsstr(instance, L"pid_");
    if (!p) return 0;
    p += 4;
    if (*p < L'0' || *p > L'9') return 0;
    unsigned long value = 0;
    while (*p >= L'0' && *p <= L'9') {
        value = value * 10 + (unsigned long)(*p - L'0');
        if (value > 0xFFFFFFFFUL) return 0;
        ++p;
    }
    return (DWORD)value;
}
static void gpu_process_name(DWORD pid, wchar_t *out, DWORD cch) {
    out[0] = 0;
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (h) {
        DWORD n = cch;
        if (!QueryFullProcessImageNameW(h, 0, out, &n)) out[0] = 0;
        CloseHandle(h);
    }
    if (!out[0]) swprintf_s(out, cch, L"PID %lu (name unavailable)", (unsigned long)pid);
    else {
        wchar_t *base = wcsrchr(out, L'\\');
        if (base && base[1]) memmove(out, base + 1, (wcslen(base + 1) + 1) * sizeof(wchar_t));
    }
}
static void sample_gpu_processes(PDH_HCOUNTER counter) {
    GpuProcessUsage all[128]; unsigned int used = 0;
    ZeroMemory(all, sizeof(all));
    g_gpu_process_count = 0; g_gpu_process_valid = FALSE;
    ZeroMemory(g_gpu_processes, sizeof(g_gpu_processes));
    DWORD bytes = 0, count = 0;
    PDH_STATUS st = PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE, &bytes, &count, NULL);
    if (st != PDH_MORE_DATA || !bytes) return;
    BYTE *buffer = (BYTE *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, bytes);
    if (!buffer) return;
    st = PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE, &bytes, &count,
                                      (PDH_FMT_COUNTERVALUE_ITEM_W *)buffer);
    if (st == ERROR_SUCCESS) {
        PDH_FMT_COUNTERVALUE_ITEM_W *items = (PDH_FMT_COUNTERVALUE_ITEM_W *)buffer;
        for (DWORD i = 0; i < count; ++i) {
            if (items[i].FmtValue.CStatus != PDH_CSTATUS_VALID_DATA &&
                items[i].FmtValue.CStatus != PDH_CSTATUS_NEW_DATA) continue;
            DWORD pid = parse_gpu_pid(items[i].szName);
            if (!pid) continue;
            double value = items[i].FmtValue.doubleValue;
            if (value < 0.0) continue;
            unsigned int slot;
            for (slot = 0; slot < used; ++slot) if (all[slot].pid == pid) break;
            if (slot == used) {
                if (used >= 128) continue;
                all[slot].pid = pid;
                gpu_process_name(pid, all[slot].name, MAX_PATH);
                ++used;
            }
            all[slot].activity += value;
        }
    }
    HeapFree(GetProcessHeap(), 0, buffer);
    for (unsigned int i = 0; i < used; ++i) {
        for (unsigned int j = i + 1; j < used; ++j) {
            if (all[j].activity > all[i].activity) {
                GpuProcessUsage tmp = all[i]; all[i] = all[j]; all[j] = tmp;
            }
        }
    }
    g_gpu_process_count = used < GPU_PROCESS_LIMIT ? used : GPU_PROCESS_LIMIT;
    for (unsigned int i = 0; i < g_gpu_process_count; ++i) g_gpu_processes[i] = all[i];
    g_gpu_process_valid = used > 0;
}

static BOOL g_memory_valid;
static BOOL g_memory_pressure;
static unsigned int g_adapter_count;
static struct {
    wchar_t name[96];
    UINT64 local_usage, local_budget, nonlocal_usage, nonlocal_budget;
} g_adapters[8];

static void emit(GpuTelemetryAddRow add,const wchar_t *key,const wchar_t *value) {
    if(add) add(key,value && *value ? value : L"Not available");
}
static BOOL init_query(void) {
    if(g_query_ready) return TRUE;
    if(PdhOpenQueryW(NULL,0,&g_query)!=ERROR_SUCCESS) return FALSE;
    if(PdhAddEnglishCounterW(g_query,L"\\GPU Engine(*)\\Utilization Percentage",0,&g_engine_counter)!=ERROR_SUCCESS) {
        PdhCloseQuery(g_query); g_query=NULL; return FALSE;
    }
    g_query_ready=TRUE;
    PdhCollectQueryData(g_query);
    return TRUE;
}
static void sample_engines(void) {
    g_engine_valid=FALSE; g_engine_sum=0; g_engine_max=0; g_engine_name[0]=0;
    if(!init_query() || PdhCollectQueryData(g_query)!=ERROR_SUCCESS) return;
    DWORD bytes=0, count=0;
    PDH_STATUS st=PdhGetFormattedCounterArrayW(g_engine_counter,PDH_FMT_DOUBLE,&bytes,&count,NULL);
    if(st!=PDH_MORE_DATA || bytes==0) return;
    BYTE *buffer=(BYTE*)HeapAlloc(GetProcessHeap(),HEAP_ZERO_MEMORY,bytes);
    if(!buffer) return;
    st=PdhGetFormattedCounterArrayW(g_engine_counter,PDH_FMT_DOUBLE,&bytes,&count,(PDH_FMT_COUNTERVALUE_ITEM_W*)buffer);
    if(st==ERROR_SUCCESS) {
        PDH_FMT_COUNTERVALUE_ITEM_W *items=(PDH_FMT_COUNTERVALUE_ITEM_W*)buffer;
        for(DWORD i=0;i<count;i++) {
            if(items[i].FmtValue.CStatus!=PDH_CSTATUS_VALID_DATA &&
               items[i].FmtValue.CStatus!=PDH_CSTATUS_NEW_DATA) continue;
            double v=items[i].FmtValue.doubleValue;
            if(v<0) continue;
            g_engine_sum+=v;
            if(v>g_engine_max) {
                g_engine_max=v;
                wcsncpy_s(g_engine_name,160,items[i].szName,_TRUNCATE);
            }
            g_engine_valid=TRUE;
        }
    }
    HeapFree(GetProcessHeap(),0,buffer);
    sample_gpu_processes(g_engine_counter);
}
static void sample_memory(void) {
    IDXGIFactory1 *factory=NULL;
    g_memory_valid=FALSE; g_memory_pressure=FALSE; g_adapter_count=0;
    ZeroMemory(g_adapters,sizeof(g_adapters));
    if(FAILED(CreateDXGIFactory1(&IID_IDXGIFactory1,(void**)&factory)) || !factory) return;
    for(UINT i=0;i<8;i++) {
        IDXGIAdapter1 *adapter=NULL;
        HRESULT hr=IDXGIFactory1_EnumAdapters1(factory,i,&adapter);
        if(hr==DXGI_ERROR_NOT_FOUND) break;
        if(FAILED(hr) || !adapter) break;
        DXGI_ADAPTER_DESC1 desc; ZeroMemory(&desc,sizeof(desc));
        if(SUCCEEDED(IDXGIAdapter1_GetDesc1(adapter,&desc)) && !(desc.Flags&DXGI_ADAPTER_FLAG_SOFTWARE)) {
            IDXGIAdapter3 *adapter3=NULL;
            if(SUCCEEDED(IDXGIAdapter1_QueryInterface(adapter,&IID_IDXGIAdapter3,(void**)&adapter3)) && adapter3) {
                DXGI_QUERY_VIDEO_MEMORY_INFO local,nonlocal;
                ZeroMemory(&local,sizeof(local)); ZeroMemory(&nonlocal,sizeof(nonlocal));
                HRESULT a=IDXGIAdapter3_QueryVideoMemoryInfo(adapter3,0,DXGI_MEMORY_SEGMENT_GROUP_LOCAL,&local);
                HRESULT b=IDXGIAdapter3_QueryVideoMemoryInfo(adapter3,0,DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL,&nonlocal);
                if(SUCCEEDED(a) || SUCCEEDED(b)) {
                    unsigned int n=g_adapter_count++;
                    wcsncpy_s(g_adapters[n].name,96,desc.Description,_TRUNCATE);
                    if(SUCCEEDED(a)) { g_adapters[n].local_usage=local.CurrentUsage; g_adapters[n].local_budget=local.Budget; }
                    if(SUCCEEDED(b)) { g_adapters[n].nonlocal_usage=nonlocal.CurrentUsage; g_adapters[n].nonlocal_budget=nonlocal.Budget; }
                    if((SUCCEEDED(a)&&local.Budget && local.CurrentUsage*100ULL>=local.Budget*90ULL) ||
                       (SUCCEEDED(b)&&nonlocal.Budget && nonlocal.CurrentUsage*100ULL>=nonlocal.Budget*90ULL))
                        g_memory_pressure=TRUE;
                    g_memory_valid=TRUE;
                }
                IDXGIAdapter3_Release(adapter3);
            }
        }
        IDXGIAdapter1_Release(adapter);
    }
    IDXGIFactory1_Release(factory);
}
void gpu_telemetry_sample(void) {
    sample_engines();
    sample_memory();
}
void gpu_telemetry_report(GpuTelemetryAddRow add) {
    wchar_t value[256],key[96];
    if(g_engine_valid) {
        swprintf_s(value,256,L"Peak engine %.1f%% (%s); summed engine activity %.1f%% (may exceed 100%% across engines)",
            g_engine_max,g_engine_name,g_engine_sum);
        emit(add,L"GPU engine activity",value);
    } else emit(add,L"GPU engine activity",L"Unavailable: GPU Engine performance counters are not exposed by this driver");
    if(g_gpu_process_valid) {
        for(unsigned int i=0;i<g_gpu_process_count;i++) {
            swprintf_s(key,96,L"Top GPU process %u",i+1);
            swprintf_s(value,256,L"%s (PID %lu): %.1f%% summed engine activity",g_gpu_processes[i].name,(unsigned long)g_gpu_processes[i].pid,g_gpu_processes[i].activity);
            emit(add,key,value);
        }
        emit(add,L"GPU process attribution note",L"Engine percentages are summed across engines and can exceed 100%; they are not VRAM usage or a single-GPU utilization percentage");
    } else emit(add,L"GPU process attribution",L"Unavailable: GPU Engine counters did not expose parseable per-process instances or process access was unavailable");
    if(!g_memory_valid) emit(add,L"GPU video memory telemetry",L"Unavailable: DXGI video-memory budget query is not supported by this adapter/driver");
    for(unsigned int i=0;i<g_adapter_count;i++) {
        swprintf_s(key,96,L"GPU local memory %u",i+1);
        if(g_adapters[i].local_budget) {
            swprintf_s(value,256,L"%s: %.2f / %.2f GB budget (%.1f%%)",
                g_adapters[i].name,(double)g_adapters[i].local_usage/1073741824.0,
                (double)g_adapters[i].local_budget/1073741824.0,
                100.0*(double)g_adapters[i].local_usage/(double)g_adapters[i].local_budget);
        } else swprintf_s(value,256,L"%s: local memory budget unavailable",g_adapters[i].name);
        emit(add,key,value);
        swprintf_s(key,96,L"GPU shared memory %u",i+1);
        if(g_adapters[i].nonlocal_budget) {
            swprintf_s(value,256,L"%s: %.2f / %.2f GB budget (%.1f%%)",
                g_adapters[i].name,(double)g_adapters[i].nonlocal_usage/1073741824.0,
                (double)g_adapters[i].nonlocal_budget/1073741824.0,
                100.0*(double)g_adapters[i].nonlocal_usage/(double)g_adapters[i].nonlocal_budget);
        } else swprintf_s(value,256,L"%s: shared memory budget unavailable",g_adapters[i].name);
        emit(add,key,value);
    }
}
BOOL gpu_telemetry_memory_pressure(void) { return g_memory_valid && g_memory_pressure; }
