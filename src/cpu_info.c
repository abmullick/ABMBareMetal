#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <intrin.h>
#ifndef XSTATE_MASK_AVX
#define XSTATE_MASK_AVX 0x4
#endif
#include <stdint.h>
#include <stdio.h>
#include <wchar.h>
#include <string.h>
#include "cpu_info.h"

static unsigned long long g_prev_idle, g_prev_kernel, g_prev_user;
static BOOL g_have_cpu_sample = FALSE;

static void emit(CpuAddRow add_row, const wchar_t *key, const wchar_t *value) {
    if (add_row) add_row(key, value && *value ? value : L"Not available");
}
static void emit_u64(CpuAddRow add_row, const wchar_t *key, unsigned long long value) {
    wchar_t text[128];
    swprintf_s(text, 128, L"%llu", value);
    emit(add_row, key, text);
}
static unsigned int bit_count(ULONG_PTR value) {
    unsigned int n = 0;
    while (value) { value &= value - 1; ++n; }
    return n;
}

void collect_cpu_info(CpuAddRow add_row) {
    if (!add_row) return;
#if defined(_M_IX86) || defined(_M_X64)
    int r[4] = {0};
    __cpuid(r, 0);
    int max_leaf = r[0];
    wchar_t vendor[32];
    swprintf_s(vendor, 32, L"%.4S%.4S%.4S", (const char*)&r[1], (const char*)&r[3], (const char*)&r[2]);
    emit(add_row, L"CPU vendor ID", vendor);

    if (max_leaf >= 1) {
        __cpuidex(r, 1, 0);
        unsigned int eax = (unsigned int)r[0];
        unsigned int ecx = (unsigned int)r[2];
        unsigned int edx = (unsigned int)r[3];
        unsigned int base_family = (eax >> 8) & 0xF;
        unsigned int base_model = (eax >> 4) & 0xF;
        unsigned int ext_family = (eax >> 20) & 0xFF;
        unsigned int ext_model = (eax >> 16) & 0xF;
        unsigned int family = base_family == 0xF ? base_family + ext_family : base_family;
        unsigned int model = (base_family == 0x6 || base_family == 0xF) ? (ext_model << 4) | base_model : base_model;
        wchar_t id[128];
        swprintf_s(id, 128, L"Family %u, Model %u, Stepping %u", family, model, eax & 0xF);
        emit(add_row, L"CPU family/model/stepping", id);

        emit(add_row, L"SSE2", (edx & (1u << 26)) ? L"Supported" : L"Not supported");
        emit(add_row, L"SSE4.2", (ecx & (1u << 20)) ? L"Supported" : L"Not supported");
        emit(add_row, L"AES-NI", (ecx & (1u << 25)) ? L"Supported" : L"Not supported");
        emit(add_row, L"Hardware virtualization (VMX)", (ecx & (1u << 5)) ? L"Supported" : L"Not reported");
        BOOL osxsave = (ecx & (1u << 27)) != 0;
        BOOL avx_hw = (ecx & (1u << 28)) != 0;
        BOOL avx_os = FALSE;
        if (osxsave && avx_hw) {
            DWORD64 enabled_xstate = GetEnabledXStateFeatures();
            avx_os = (enabled_xstate & XSTATE_MASK_AVX) != 0;
        }
        emit(add_row, L"AVX", avx_hw && avx_os ? L"Available (CPU + OS)" : avx_hw ? L"CPU supports; OS state unavailable" : L"Not supported");

        if (max_leaf >= 7) {
            __cpuidex(r, 7, 0);
            unsigned int ebx = (unsigned int)r[1];
            emit(add_row, L"AVX2", ((ebx & (1u << 5)) && avx_os) ? L"Available (CPU + OS)" : (ebx & (1u << 5)) ? L"CPU supports; OS state unavailable" : L"Not supported");
            emit(add_row, L"BMI1", (ebx & (1u << 3)) ? L"Supported" : L"Not supported");
            emit(add_row, L"BMI2", (ebx & (1u << 8)) ? L"Supported" : L"Not supported");
            emit(add_row, L"SHA extensions", (ebx & (1u << 29)) ? L"Supported" : L"Not supported");
        }
    }

    __cpuid(r, (int)0x80000000);
    unsigned int max_extended_leaf = (unsigned int)r[0];
    if (max_extended_leaf >= 0x80000004) {
        char brand_ascii[49] = {0};
        wchar_t brand[128] = {0};
        for (int leaf = 0; leaf < 3; ++leaf) {
            __cpuidex(r, (int)(0x80000002 + leaf), 0);
            memcpy(brand_ascii + leaf * 16, r, 16);
        }
        brand_ascii[48] = '\0';
        MultiByteToWideChar(CP_ACP, 0, brand_ascii, -1, brand, 128);
        emit(add_row, L"CPU brand string", brand);
    }
#else
    emit(add_row, L"CPU feature scan", L"CPUID scan is not implemented for this architecture");
#endif

    DWORD bytes = 0;
    GetLogicalProcessorInformationEx(RelationAll, NULL, &bytes);
    if (GetLastError() == ERROR_INSUFFICIENT_BUFFER && bytes) {
        SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX *buffer =
            (SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, bytes);
        if (buffer && GetLogicalProcessorInformationEx(RelationAll, buffer, &bytes)) {
            DWORD offset = 0;
            unsigned int cores = 0, packages = 0, numa = 0, cache_index = 0;
            while (offset < bytes) {
                SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX *entry =
                    (SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*)((BYTE*)buffer + offset);
                if (!entry->Size) break;
                if (entry->Relationship == RelationProcessorCore) ++cores;
                else if (entry->Relationship == RelationProcessorPackage) ++packages;
                else if (entry->Relationship == RelationNumaNode) ++numa;
                else if (entry->Relationship == RelationCache) {
                    CACHE_RELATIONSHIP *cache = &entry->Cache;
                    wchar_t key[80], value[160];
                    swprintf_s(key, 80, L"L%u cache %u", cache->Level, ++cache_index);
                    swprintf_s(value, 160, L"%u KB, %u-way, line %u bytes, %s",
                        cache->CacheSize / 1024, cache->Associativity, cache->LineSize,
                        cache->Type == CacheData ? L"Data" :
                        cache->Type == CacheInstruction ? L"Instruction" :
                        cache->Type == CacheUnified ? L"Unified" : L"Unknown");
                    emit(add_row, key, value);
                }
                offset += entry->Size;
            }
            emit_u64(add_row, L"Physical CPU cores", cores);
            emit_u64(add_row, L"CPU packages", packages);
            emit_u64(add_row, L"NUMA nodes", numa);
            HeapFree(GetProcessHeap(), 0, buffer);
        } else if (buffer) {
            HeapFree(GetProcessHeap(), 0, buffer);
        }
    }

    SYSTEM_INFO si;
    GetNativeSystemInfo(&si);
    emit_u64(add_row, L"Logical processors (Windows)", si.dwNumberOfProcessors);
}

BOOL get_cpu_utilization(double *percent) {
    FILETIME idle, kernel, user;
    if (!percent || !GetSystemTimes(&idle, &kernel, &user)) return FALSE;
    ULARGE_INTEGER i, k, u;
    i.LowPart = idle.dwLowDateTime; i.HighPart = idle.dwHighDateTime;
    k.LowPart = kernel.dwLowDateTime; k.HighPart = kernel.dwHighDateTime;
    u.LowPart = user.dwLowDateTime; u.HighPart = user.dwHighDateTime;
    if (!g_have_cpu_sample) {
        g_prev_idle = i.QuadPart; g_prev_kernel = k.QuadPart; g_prev_user = u.QuadPart;
        g_have_cpu_sample = TRUE;
        return FALSE;
    }
    unsigned long long di = i.QuadPart - g_prev_idle;
    unsigned long long dk = k.QuadPart - g_prev_kernel;
    unsigned long long du = u.QuadPart - g_prev_user;
    g_prev_idle = i.QuadPart; g_prev_kernel = k.QuadPart; g_prev_user = u.QuadPart;
    unsigned long long total = dk + du;
    if (!total) return FALSE;
    *percent = 100.0 * (double)(total > di ? total - di : 0) / (double)total;
    if (*percent > 100.0) *percent = 100.0;
    return TRUE;
}
