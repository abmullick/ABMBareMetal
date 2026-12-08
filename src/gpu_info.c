#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dxgi1_2.h>
#include <stdio.h>
#include <wchar.h>
#include "gpu_info.h"

#pragma comment(lib, "dxgi.lib")

static void gpu_emit(GpuAddRow add_row, const wchar_t *key, const wchar_t *value) {
    if (add_row) add_row(key, value && *value ? value : L"Not available");
}
static void memory_text(wchar_t *out, size_t count, SIZE_T bytes) {
    swprintf_s(out, count, L"%.2f GB", (double)bytes / 1073741824.0);
}

void collect_gpu_info(GpuAddRow add_row) {
    if (!add_row) return;
    IDXGIFactory1 *factory = NULL;
    HRESULT hr = CreateDXGIFactory1(&IID_IDXGIFactory1, (void**)&factory);
    if (FAILED(hr) || !factory) {
        gpu_emit(add_row, L"DXGI inventory", L"DXGI factory unavailable");
        return;
    }

    UINT adapter_index = 0;
    for (;;) {
        IDXGIAdapter1 *adapter = NULL;
        hr = IDXGIFactory1_EnumAdapters1(factory, adapter_index, &adapter);
        if (hr == DXGI_ERROR_NOT_FOUND) break;
        if (FAILED(hr) || !adapter) break;

        DXGI_ADAPTER_DESC1 desc;
        ZeroMemory(&desc, sizeof(desc));
        if (SUCCEEDED(IDXGIAdapter1_GetDesc1(adapter, &desc))) {
            wchar_t key[96], value[256];
            swprintf_s(key, 96, L"DXGI adapter %u", adapter_index + 1);
            gpu_emit(add_row, key, desc.Description);

            swprintf_s(key, 96, L"DXGI adapter %u vendor/device", adapter_index + 1);
            swprintf_s(value, 256, L"Vendor 0x%04X, Device 0x%04X, Revision %u",
                desc.VendorId, desc.DeviceId, desc.Revision);
            gpu_emit(add_row, key, value);

            swprintf_s(key, 96, L"DXGI adapter %u dedicated video memory", adapter_index + 1);
            memory_text(value, 256, desc.DedicatedVideoMemory);
            gpu_emit(add_row, key, value);

            swprintf_s(key, 96, L"DXGI adapter %u dedicated system memory", adapter_index + 1);
            memory_text(value, 256, desc.DedicatedSystemMemory);
            gpu_emit(add_row, key, value);

            swprintf_s(key, 96, L"DXGI adapter %u shared system memory", adapter_index + 1);
            memory_text(value, 256, desc.SharedSystemMemory);
            gpu_emit(add_row, key, value);

            swprintf_s(key, 96, L"DXGI adapter %u type", adapter_index + 1);
            gpu_emit(add_row, key, (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) ? L"Software adapter" : L"Hardware adapter");

            UINT output_index = 0;
            for (;;) {
                IDXGIOutput *output = NULL;
                HRESULT output_hr = IDXGIAdapter1_EnumOutputs(adapter, output_index, &output);
                if (output_hr == DXGI_ERROR_NOT_FOUND) break;
                if (FAILED(output_hr) || !output) break;
                DXGI_OUTPUT_DESC output_desc;
                if (SUCCEEDED(IDXGIOutput_GetDesc(output, &output_desc))) {
                    wchar_t out_key[96], out_value[256];
                    swprintf_s(out_key, 96, L"DXGI adapter %u output %u", adapter_index + 1, output_index + 1);
                    swprintf_s(out_value, 256, L"%s | %s",
                        output_desc.DeviceName,
                        output_desc.AttachedToDesktop ? L"Attached to desktop" : L"Not attached");
                    gpu_emit(add_row, out_key, out_value);
                }
                IDXGIOutput_Release(output);
                ++output_index;
            }
        }
        IDXGIAdapter1_Release(adapter);
        ++adapter_index;
    }

    wchar_t count[32];
    swprintf_s(count, 32, L"%u", adapter_index);
    gpu_emit(add_row, L"DXGI adapter count", count);
    IDXGIFactory1_Release(factory);
}
